#include <efi.h>
#include <efilib.h>
#include "native-audit-http.h"
#define SELECTOS_AUDIT_CONFIG_MAX 1024
#define SELECTOS_AUDIT_BODY_MAX (64U*1024U)
#define SELECTOS_AUDIT_DEVICE_MAX 64
#define SELECTOS_AUDIT_TOKEN_MAX 256
typedef struct { CHAR8 host[16],port[6],device_id[SELECTOS_AUDIT_DEVICE_MAX],token[SELECTOS_AUDIT_TOKEN_MAX],url[96]; } SELECTOS_AUDIT_CONFIG;

/* Strict ASCII IPv4 parser: exactly four decimal octets, each 0..255. */
static BOOLEAN AuditIPv4(const CHAR8 *s, CHAR8 out[16]) {
 UINTN i=0,n=0,dots=0,value=0,digits=0,segment=0;
 if(!s) return FALSE;
 while(s[i]) { CHAR8 ch=s[i++];
  if(ch>='0'&&ch<='9') { if(digits==0){value=0;segment=i-1;} value=value*10+(UINTN)(ch-'0'); if(++digits>3||value>255||n>=15)return FALSE; out[n++]=ch; }
  else if(ch=='.'&&digits&&dots<3) { if(digits>1&&s[segment]=='0')return FALSE; if(n>=15)return FALSE; out[n++]=ch; dots++; value=digits=0; }
  else return FALSE;
 }
 if(dots!=3||!digits||n>=16||(digits>1&&s[segment]=='0'))return FALSE;
 out[n]=0; return TRUE;
}
static BOOLEAN AuditPort(const CHAR8 *s, CHAR8 out[6]) {
 UINTN i=0,value=0,n=0; if(!s||!*s)return FALSE;
 while(s[i]) { CHAR8 ch=s[i++]; if(ch<'0'||ch>'9'||++n>5)return FALSE; value=value*10+(UINTN)(ch-'0'); if(value>65535)return FALSE; }
 if(value==0||(n>1&&s[0]=='0'))return FALSE;
 AsciiStrCpy(out,s); return TRUE;
}
static BOOLEAN AuditId(const CHAR8 *s) {
 UINTN i,n=0; if(!s||!*s)return FALSE;
 for(i=0;s[i];i++){CHAR8 ch=s[i];if(!(ch>='a'&&ch<='z')&&!(ch>='A'&&ch<='Z')&&!(ch>='0'&&ch<='9')&&ch!='-'&&ch!='_'&&ch!='.')return FALSE;if(++n>80)return FALSE;}return n>=8;
}
typedef struct _SELECTOS_RNG_PROTOCOL SELECTOS_RNG_PROTOCOL;
typedef EFI_STATUS (EFIAPI *SELECTOS_RNG_GET)(SELECTOS_RNG_PROTOCOL *,EFI_GUID *,UINTN,UINT8 *);
struct _SELECTOS_RNG_PROTOCOL { SELECTOS_RNG_GET GetRNG; };
static EFI_GUID SelectOSRngGuid={0x3152bca5,0xeade,0x433d,{0x86,0x2e,0xc0,0x1c,0xdc,0x29,0x1f,0x44}};
static UINT32 AuditSequence;
static BOOLEAN AuditGenerateId(const EFI_TIME *t, CHAR8 out[64]) {
 UINTN n=0,i;UINT8 random[16];SELECTOS_RNG_PROTOCOL *rng=NULL;EFI_STATUS status;
 if(!t||!out)return FALSE;
 out[n++]='s';out[n++]='e';out[n++]='l';out[n++]='-';
 out[n++]=(CHAR8)('0'+(t->Year/1000)%10);out[n++]=(CHAR8)('0'+(t->Year/100)%10);out[n++]=(CHAR8)('0'+(t->Year/10)%10);out[n++]=(CHAR8)('0'+t->Year%10);
 out[n++]='-';out[n++]=(CHAR8)('0'+t->Month/10);out[n++]=(CHAR8)('0'+t->Month%10);out[n++]=(CHAR8)('0'+t->Day/10);out[n++]=(CHAR8)('0'+t->Day%10);out[n++]='-';
 status=uefi_call_wrapper(BS->LocateProtocol,3,&SelectOSRngGuid,NULL,(VOID **)&rng);
 if(!EFI_ERROR(status)&&rng&&rng->GetRNG&&!EFI_ERROR(uefi_call_wrapper(rng->GetRNG,4,rng,NULL,sizeof(random),random))){
  static const CHAR8 hex[]="0123456789abcdef";
  for(i=0;i<sizeof(random);i++){out[n++]=hex[random[i]>>4];out[n++]=hex[random[i]&15];}
 } else {
  UINT32 seq=++AuditSequence;UINT32 div=100000;
  while(div){out[n++]=(CHAR8)('0'+(seq/div)%10);div/=10;}
 }
 out[n]=0;return AuditId(out);
}
static BOOLEAN AuditLeap(UINTN y){return y%4==0&&(y%100!=0||y%400==0);}
static BOOLEAN AuditValidTime(const EFI_TIME *t) {
 static const UINT8 days[12]={31,28,31,30,31,30,31,31,30,31,30,31}; UINTN maxday;
 if(!t||t->Year<2020||t->Year>9999||t->Month<1||t->Month>12||t->Hour>23||t->Minute>59||t->Second>59||t->Nanosecond>999999999||t->Day<1)return FALSE;
 maxday=days[t->Month-1];if(t->Month==2&&AuditLeap(t->Year))maxday++;
 if(t->Day>maxday||(t->TimeZone!=2047&&(t->TimeZone < -1440||t->TimeZone>1440))||(t->Daylight&~3))return FALSE;
 return TRUE;
}
/* Exported for the firmware entry point and the host regression harness. */
BOOLEAN SelectOSAuditParseConfig(const CHAR8 *data, UINTN length, SELECTOS_AUDIT_CONFIG *cfg) {
 CHAR8 line[320]; UINTN pos=0,seen=0;
 if(!data||!cfg||!length||length>=SELECTOS_AUDIT_CONFIG_MAX)return FALSE;
 SetMem(cfg,sizeof(*cfg),0);
 while(pos<length) { UINTN n=0; CHAR8 *eq,*v;
  while(pos<length&&data[pos]!='\n'){CHAR8 c=data[pos++];if(c=='\r'||c<0x20||c>0x7e||n+1>=sizeof(line))return FALSE;line[n++]=c;}
  if(pos<length)pos++; if(!n)continue; line[n]=0; eq=line;while(*eq&&*eq!='=')eq++;if(*eq!='=')return FALSE;*eq=0;v=eq+1;if(!*v)return FALSE;
  if(AsciiStrCmp(line,"url")==0){CHAR8 endpoint[128],*h,*slash,*colon=NULL;UINTN elen=AsciiStrLen(v);if(seen&1)return FALSE;seen|=1;if(AsciiStrnCmp(v,"http://",7)||elen>=sizeof(endpoint))return FALSE;AsciiStrCpy(endpoint,v);h=endpoint+7;slash=h;while(*slash&&*slash!='/'){if(*slash==':'){if(colon)return FALSE;colon=slash;}slash++;}if(AsciiStrCmp(slash,"/v1/native/audits"))return FALSE;
   if(colon){*colon=0;if(!AuditPort(colon+1,cfg->port))return FALSE;}else AsciiStrCpy(cfg->port,"80");
   if(!AuditIPv4(h,cfg->host))return FALSE;AsciiStrCpy(cfg->url,v);
  } else if(AsciiStrCmp(line,"device_id")==0){if(seen&2||!AuditId(v))return FALSE;seen|=2;AsciiStrCpy(cfg->device_id,v);
  } else if(AsciiStrCmp(line,"token")==0){UINTN i,nv=AsciiStrLen(v);if(seen&4||nv<32||nv>=sizeof(cfg->token))return FALSE;for(i=0;i<nv;i++)if(v[i]<0x21||v[i]>0x7e)return FALSE;seen|=4;AsciiStrCpy(cfg->token,v);
  } else return FALSE;
 }
 return seen==7;
}
static BOOLEAN AuditPut(CHAR8 *out,UINTN *used,UINTN cap,CHAR8 c){if(*used+1>=cap)return FALSE;out[(*used)++]=c;out[*used]=0;return TRUE;}
static BOOLEAN AuditText(CHAR8 *out,UINTN *used,UINTN cap,const CHAR8 *s){UINTN i;if(!s)return FALSE;for(i=0;s[i];i++)if(!AuditPut(out,used,cap,s[i]))return FALSE;return TRUE;}
static BOOLEAN AuditJsonString(CHAR8 *out,UINTN *used,UINTN cap,const CHAR8 *s){UINTN i;if(!AuditPut(out,used,cap,'"'))return FALSE;for(i=0;s&&s[i];i++){UINT8 c=(UINT8)s[i];if(c<0x20)return FALSE;if(c=='"'||c=='\\')if(!AuditPut(out,used,cap,'\\'))return FALSE;if(!AuditPut(out,used,cap,(CHAR8)c))return FALSE;}return AuditPut(out,used,cap,'"');}
/* Empty inventory values are explicit: never infer hardware we cannot read. */
BOOLEAN SelectOSAuditBuildPayload(const SELECTOS_AUDIT_CONFIG *cfg,const EFI_TIME *t,CHAR8 *out,UINTN cap,UINTN *length) {
 UINTN n=0;CHAR8 ts[40],id[64];UINTN p=0;INTN tz;
 if(!cfg||!AuditValidTime(t)||!AuditGenerateId(t,id)||!out||!length||cap>SELECTOS_AUDIT_BODY_MAX||cap<512)return FALSE;
 ts[p++]=(CHAR8)('0'+(t->Year/1000)%10);ts[p++]=(CHAR8)('0'+(t->Year/100)%10);ts[p++]=(CHAR8)('0'+(t->Year/10)%10);ts[p++]=(CHAR8)('0'+t->Year%10);
 ts[p++]='-';ts[p++]=(CHAR8)('0'+t->Month/10);ts[p++]=(CHAR8)('0'+t->Month%10);ts[p++]='-';ts[p++]=(CHAR8)('0'+t->Day/10);ts[p++]=(CHAR8)('0'+t->Day%10);ts[p++]='T';ts[p++]=(CHAR8)('0'+t->Hour/10);ts[p++]=(CHAR8)('0'+t->Hour%10);ts[p++]=':';ts[p++]=(CHAR8)('0'+t->Minute/10);ts[p++]=(CHAR8)('0'+t->Minute%10);ts[p++]=':';ts[p++]=(CHAR8)('0'+t->Second/10);ts[p++]=(CHAR8)('0'+t->Second%10);
 tz=(t->TimeZone==2047)?0:t->TimeZone;
 if(tz==0)ts[p++]='Z';else{UINTN off=(UINTN)(tz<0?-tz:tz);ts[p++]=(tz<0)?'-':'+';ts[p++]=(CHAR8)('0'+(off/60)/10);ts[p++]=(CHAR8)('0'+(off/60)%10);ts[p++]=':';ts[p++]=(CHAR8)('0'+(off%60)/10);ts[p++]=(CHAR8)('0'+(off%60)%10);}ts[p]=0;
 SetMem(out,cap,0);
#define TXT(x) do{if(!AuditText(out,&n,cap,(x)))return FALSE;}while(0)
#define JS(x) do{if(!AuditJsonString(out,&n,cap,(x)))return FALSE;}while(0)
 TXT("{\"device_id\":");JS(cfg->device_id);TXT(",\"audit_id\":");JS(id);TXT(",\"collected_at\":");JS(ts);
 TXT(",\"manufacturer\":\"\",\"model\":\"\",\"firmware_vendor\":\"\",\"firmware_version\":\"\",\"boot_mode\":\"UEFI\",\"cpu_model\":\"\",\"cpu_cores\":0,\"memory_bytes\":0,\"selectos_version\":\"native-dev\",\"disks\":[],\"boot_entries\":[]}");
 *length=n;return n<=SELECTOS_AUDIT_BODY_MAX;
#undef TXT
#undef JS
}
