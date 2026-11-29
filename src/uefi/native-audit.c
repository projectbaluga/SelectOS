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
 UINTN i=0,n=0,dots=0,value=0,digits=0;
 if(!s) return FALSE;
 while(s[i] && n<15) { CHAR8 c=s[i++];
  if(c>='0'&&c<='9') { value=value*10+(UINTN)(c-'0'); if(++digits>3||value>255)return FALSE; out[n++]=c; }
  else if(c=='.'&&digits&&dots<3) { out[n++]=c; dots++; value=digits=0; }
  else return FALSE;
 }
 if(s[i]||dots!=3||!digits||out[n-1]=='.') return FALSE;
 out[n]=0; return TRUE;
}
static BOOLEAN AuditId(const CHAR8 *s) {
 UINTN i,n=0; if(!s||!*s)return FALSE;
 for(i=0;s[i];i++){CHAR8 c=s[i]; if(!(c>='a'&&c<='z')&&!(c>='A'&&c<='Z')&&!(c>='0'&&c<='9')&&c!='-'&&c!='_'&&c!='.')return FALSE; if(++n>=SELECTOS_AUDIT_DEVICE_MAX)return FALSE;} return TRUE;
}
/* Exported for the firmware entry point and the host regression harness. */
BOOLEAN SelectOSAuditParseConfig(const CHAR8 *data, UINTN length, SELECTOS_AUDIT_CONFIG *cfg) {
 CHAR8 line[320]; UINTN pos=0,seen=0;
 if(!data||!cfg||!length||length>=SELECTOS_AUDIT_CONFIG_MAX)return FALSE;
 SetMem(cfg,sizeof(*cfg),0);
 while(pos<length) { UINTN n=0; CHAR8 *eq,*v;
  while(pos<length&&data[pos]!='\n'){CHAR8 c=data[pos++];if(c=='\r'||c<0x20||c>0x7e||n+1>=sizeof(line))return FALSE;line[n++]=c;}
  if(pos<length)pos++; if(!n)continue; line[n]=0; eq=line;while(*eq&&*eq!='=')eq++;if(*eq!='=')return FALSE;*eq=0;v=eq+1;if(!*v)return FALSE;
  if(AsciiStrCmp(line,"url")==0){CHAR8 *h,*slash,*colon=NULL;if(seen&1)return FALSE;seen|=1;if(AsciiStrnCmp(v,"http://",7))return FALSE;h=v+7;slash=h;while(*slash&&*slash!='/'){if(*slash==':')colon=slash;slash++;}if(AsciiStrCmp(slash,"/v1/native/audits"))return FALSE;
   if(colon){*colon=0;if(!colon[1]||AsciiStrLen(colon+1)>5)return FALSE;AsciiStrCpy(cfg->port,colon+1);}else AsciiStrCpy(cfg->port,"80");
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
 UINTN n=0;CHAR8 ts[32];UINTN p=0;if(!cfg||!t||!out||!length||cap>SELECTOS_AUDIT_BODY_MAX||cap<512)return FALSE;
 ts[p++]=(CHAR8)('0'+(t->Year/1000)%10);ts[p++]=(CHAR8)('0'+(t->Year/100)%10);ts[p++]=(CHAR8)('0'+(t->Year/10)%10);ts[p++]=(CHAR8)('0'+t->Year%10);
 ts[p++]='-';ts[p++]=(CHAR8)('0'+t->Month/10);ts[p++]=(CHAR8)('0'+t->Month%10);ts[p++]='-';ts[p++]=(CHAR8)('0'+t->Day/10);ts[p++]=(CHAR8)('0'+t->Day%10);ts[p++]='T';ts[p++]=(CHAR8)('0'+t->Hour/10);ts[p++]=(CHAR8)('0'+t->Hour%10);ts[p++]=':';ts[p++]=(CHAR8)('0'+t->Minute/10);ts[p++]=(CHAR8)('0'+t->Minute%10);ts[p++]=':';ts[p++]=(CHAR8)('0'+t->Second/10);ts[p++]=(CHAR8)('0'+t->Second%10);ts[p++]='Z';ts[p]=0;
 SetMem(out,cap,0);
#define TXT(x) do{if(!AuditText(out,&n,cap,(x)))return FALSE;}while(0)
#define JS(x) do{if(!AuditJsonString(out,&n,cap,(x)))return FALSE;}while(0)
 TXT("{\"device_id\":");JS(cfg->device_id);TXT(",\"audit_id\":");JS(ts);TXT(",\"collected_at\":");JS(ts);
 TXT(",\"manufacturer\":\"\",\"model\":\"\",\"firmware_vendor\":\"\",\"firmware_version\":\"\",\"boot_mode\":\"UEFI\",\"cpu_model\":\"\",\"cpu_cores\":0,\"memory_bytes\":0,\"selectos_version\":\"native-dev\",\"disks\":[],\"boot_entries\":[]}");
 *length=n;return n<=SELECTOS_AUDIT_BODY_MAX;
#undef TXT
#undef JS
}
