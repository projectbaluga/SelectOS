#include <efi.h>
#include <efilib.h>
#include "native-audit-http.h"
#include "native-audit.h"

#define AUDIT_CONFIG_MAX 1024U
#define AUDIT_BODY_MAX (64U * 1024U)
#define AUDIT_TOKEN_MAX 256U
#define AUDIT_DEVICE_MAX 64U
#define AUDIT_TEXT_MAX 256U
#define AUDIT_HTTP_TIMEOUT_MS 5000U
#define AUDIT_CANCEL_GRACE_MS 2000U
#define SMBIOS_TABLE_MAX (1024U * 1024U)
#ifdef SELECTOS_QEMU_TEST_DIAGNOSTICS
static EFI_SYSTEM_TABLE *AuditDiagTable;
static VOID AuditDiag(const CHAR16 *marker) { if(AuditDiagTable&&AuditDiagTable->ConOut) (void)uefi_call_wrapper(AuditDiagTable->ConOut->OutputString,2,AuditDiagTable->ConOut,(CHAR16 *)marker); }
#else
#define AuditDiag(marker) ((void)0)
#endif

static UINTN AsciiStrLen(const CHAR8 *s) { UINTN n=0; if(s)while(s[n])++n; return n; }
static INTN AsciiStrCmp(const CHAR8 *a,const CHAR8 *b) { UINTN i=0; if(!a||!b)return a==b?0:(a?1:-1); while(a[i]&&a[i]==b[i])++i; return (INTN)((UINT8)a[i]-(UINT8)b[i]); }
static INTN AsciiStrnCmp(const CHAR8 *a,const CHAR8 *b,UINTN n) { UINTN i; if(!a||!b)return a==b?0:(a?1:-1); for(i=0;i<n;++i){if(a[i]!=b[i]||!a[i]||!b[i])return (INTN)((UINT8)a[i]-(UINT8)b[i]);} return 0; }
static CHAR8 *AsciiStrCpy(CHAR8 *dst,const CHAR8 *src) { UINTN i=0; if(!dst||!src)return dst; do{dst[i]=src[i];}while(src[i++]); return dst; }
static CHAR8 *AsciiStrCat(CHAR8 *dst,const CHAR8 *src) { UINTN i=AsciiStrLen(dst),j=0; if(!dst||!src)return dst; do{dst[i+j]=src[j];}while(src[j++]); return dst; }

typedef struct {
    CHAR8 host[16], port[6], device_id[AUDIT_DEVICE_MAX];
    CHAR8 token[AUDIT_TOKEN_MAX], url[96];
} AUDIT_CONFIG;

typedef struct {
    CHAR8 manufacturer[AUDIT_TEXT_MAX], model[AUDIT_TEXT_MAX];
    CHAR8 firmware_vendor[AUDIT_TEXT_MAX], firmware_version[AUDIT_TEXT_MAX];
    CHAR8 bios_vendor[AUDIT_TEXT_MAX], bios_version[AUDIT_TEXT_MAX];
    CHAR8 board_manufacturer[AUDIT_TEXT_MAX], board_product[AUDIT_TEXT_MAX];
    CHAR8 boot_label[AUDIT_TEXT_MAX], boot_path[AUDIT_TEXT_MAX];
} AUDIT_INVENTORY;

static EFI_GUID AuditRngGuid = {0x3152bca5,0xeade,0x433d,{0x86,0x2e,0xc0,0x1c,0xdc,0x29,0x1f,0x44}};
static EFI_GUID AuditHttpServiceGuid = EFI_HTTP_SERVICE_BINDING_PROTOCOL_GUID;
static EFI_GUID AuditHttpGuid = EFI_HTTP_PROTOCOL_GUID;
static EFI_GUID AuditSmbiosGuid = {0xeb9d2d31,0x2d88,0x11d3,{0x9a,0x16,0x00,0x90,0x27,0x3f,0xc1,0x4d}};
static EFI_GUID AuditSmbios3Guid = {0xf2fd1544,0x9794,0x4a2c,{0x99,0x2e,0xe5,0xbb,0xcf,0x20,0xe3,0x94}};

typedef struct _AUDIT_RNG AUDIT_RNG;
typedef EFI_STATUS (EFIAPI *AUDIT_GET_RNG)(AUDIT_RNG *, EFI_GUID *, UINTN, UINT8 *);
struct _AUDIT_RNG { AUDIT_GET_RNG GetRNG; };

static BOOLEAN AuditIdValid(const CHAR8 *s) {
    UINTN i,n=0;
    if (!s) return FALSE;
    for (i=0;s[i];++i) {
        CHAR8 c=s[i];
        if (!((c>='a'&&c<='z')||(c>='A'&&c<='Z')||(c>='0'&&c<='9')||c=='-'||c=='_'||c=='.') || ++n>80) return FALSE;
    }
    return n>=8;
}
static BOOLEAN AuditIPv4(const CHAR8 *s, CHAR8 out[16]) {
    UINTN i=0,n=0,dots=0,value=0,digits=0,start=0;
    if (!s || !*s) return FALSE;
    while (s[i]) {
        CHAR8 c=s[i++];
        if (c>='0'&&c<='9') {
            if (!digits) { value=0; start=i-1; }
            value=value*10+(UINTN)(c-'0');
            if (++digits>3 || value>255 || n>=15) return FALSE;
            out[n++]=c;
        } else if (c=='.' && digits && dots<3) {
            if (digits>1 && s[start]=='0') return FALSE;
            out[n++]='.'; ++dots; digits=0; value=0;
        } else return FALSE;
    }
    if (dots!=3 || !digits || (digits>1 && s[start]=='0')) return FALSE;
    out[n]=0; return TRUE;
}
static BOOLEAN AuditPort(const CHAR8 *s, CHAR8 out[6]) {
    UINTN i,n=0,value=0;
    if (!s || !*s) return FALSE;
    for (i=0;s[i];++i) {
        if (s[i]<'0'||s[i]>'9'||++n>5) return FALSE;
        value=value*10+(UINTN)(s[i]-'0');
        if (value>65535) return FALSE;
    }
    if (!value || (n>1&&s[0]=='0')) return FALSE;
    AsciiStrCpy(out,s); return TRUE;
}
static BOOLEAN AuditParseConfig(const CHAR8 *data, UINTN length, AUDIT_CONFIG *cfg) {
    CHAR8 line[320]; UINTN pos=0,seen=0;
    if (!data||!cfg||!length||length>=AUDIT_CONFIG_MAX) return FALSE;
    SetMem(cfg,sizeof(*cfg),0);
    while (pos<length) {
        UINTN n=0; CHAR8 *eq,*v;
        while (pos<length && data[pos]!='\n') {
            CHAR8 c=data[pos++];
            if (c=='\r'||c<0x20||c>0x7e||n+1>=sizeof(line)) return FALSE;
            line[n++]=c;
        }
        if (pos<length) ++pos;
        if (!n) continue;
        line[n]=0; eq=line; while (*eq&&*eq!='=') ++eq;
        if (*eq!='=') return FALSE;
        *eq=0; v=eq+1; if (!*v) return FALSE;
        if (AsciiStrCmp(line,"url")==0) {
            CHAR8 endpoint[128],*host,*slash,*colon=NULL; UINTN len=AsciiStrLen(v);
            if ((seen&1)||len>=sizeof(endpoint)||len>=sizeof(cfg->url)||AsciiStrnCmp(v,"http://",7)) return FALSE;
            seen|=1; AsciiStrCpy(endpoint,v); host=endpoint+7; slash=host;
            while (*slash&&*slash!='/') { if (*slash==':') { if(colon)return FALSE; colon=slash; } ++slash; }
            if (AsciiStrCmp(slash,"/v1/native/audits")) return FALSE;
            *slash=0;
            if (colon) { *colon=0; if(!AuditPort(colon+1,cfg->port))return FALSE; }
            else AsciiStrCpy(cfg->port,"80");
            if (!AuditIPv4(host,cfg->host)) return FALSE;
            AsciiStrCpy(cfg->url,v);
        } else if (AsciiStrCmp(line,"device_id")==0) {
            if ((seen&2)||!AuditIdValid(v)||AsciiStrLen(v)>=sizeof(cfg->device_id)) return FALSE;
            seen|=2; AsciiStrCpy(cfg->device_id,v);
        } else if (AsciiStrCmp(line,"token")==0) {
            UINTN i,nv=AsciiStrLen(v);
            if ((seen&4)||nv<32||nv>=sizeof(cfg->token)) return FALSE;
            for(i=0;i<nv;++i) if(v[i]<0x21||v[i]>0x7e)return FALSE;
            seen|=4; AsciiStrCpy(cfg->token,v);
        } else return FALSE;
    }
    return seen==7;
}
static BOOLEAN AuditLeap(UINTN y) { return y%4==0&&(y%100!=0||y%400==0); }
static BOOLEAN AuditValidTime(const EFI_TIME *t) {
    static const UINT8 days[12]={31,28,31,30,31,30,31,31,30,31,30,31};
    UINTN maxday;
    if(!t||t->Year<2020||t->Year>9999||t->Month<1||t->Month>12||t->Day<1||
       t->Hour>23||t->Minute>59||t->Second>59||t->Nanosecond>999999999||
       t->TimeZone==2047||t->TimeZone < -1440||t->TimeZone>1440||(t->Daylight&~3)) return FALSE;
    maxday=days[t->Month-1]; if(t->Month==2&&AuditLeap(t->Year))++maxday;
    return t->Day<=maxday;
}
static BOOLEAN AuditGenerateId(const EFI_TIME *t, CHAR8 out[64]) {
    UINT8 random[16]; UINTN n=0,i; AUDIT_RNG *rng=NULL; EFI_STATUS st;
    static const CHAR8 hex[]="0123456789abcdef";
    if(!t||!out)return FALSE;
    AsciiStrCpy(out,"sel-"); n=4;
#define DIGIT(v) out[n++]=(CHAR8)('0'+(v))
    DIGIT((t->Year/1000)%10); DIGIT((t->Year/100)%10); DIGIT((t->Year/10)%10); DIGIT(t->Year%10);
    out[n++]='-'; DIGIT(t->Month/10); DIGIT(t->Month%10); DIGIT(t->Day/10); DIGIT(t->Day%10); out[n++]='-';
#undef DIGIT
    st=uefi_call_wrapper(BS->LocateProtocol,3,&AuditRngGuid,NULL,(VOID **)&rng);
    if(EFI_ERROR(st)||!rng||!rng->GetRNG){AuditDiag(L"SELECTOS_AUDIT_RNG_PROTOCOL_MISSING\\r\\n");return FALSE;}
    if(EFI_ERROR(uefi_call_wrapper(rng->GetRNG,4,rng,NULL,sizeof(random),random))){AuditDiag(L"SELECTOS_AUDIT_RNG_GET_FAILED\\r\\n");return FALSE;}
    AuditDiag(L"SELECTOS_AUDIT_RNG_OK\\r\\n");
    for(i=0;i<sizeof(random);++i){out[n++]=hex[random[i]>>4];out[n++]=hex[random[i]&15];}
    out[n]=0; return AuditIdValid(out);
}
static CHAR8 AuditAscii(CHAR16 c) { return (c>=0x20&&c<=0x7e)?(CHAR8)c:'?'; }
static VOID AuditFrom16(const CHAR16 *src, CHAR8 *dst, UINTN cap) {
    UINTN i=0; if(!dst||!cap)return;
    if(src) while(src[i]&&i+1<cap){dst[i]=AuditAscii(src[i]);++i;}
    dst[i]=0;
}
static VOID AuditNumber(UINTN value, CHAR8 *out, UINTN cap) {
    CHAR8 tmp[24]; UINTN n=0,i=0;
    do{tmp[n++]=(CHAR8)('0'+value%10);value/=10;}while(value&&n<sizeof(tmp));
    while(n&&i+1<cap)out[i++]=tmp[--n]; out[i]=0;
}
static BOOLEAN AuditChecksum(const UINT8 *p, UINTN n) {
    UINTN i; UINT8 sum=0; for(i=0;i<n;++i)sum=(UINT8)(sum+p[i]); return sum==0;
}
static VOID AuditSmbiosString(const UINT8 *structure, UINTN formatted, UINTN end,
                              UINT8 index, CHAR8 *out, UINTN cap) {
    const UINT8 *p; UINTN current=1,n=0;
    if(!out||!cap)return;out[0]=0;
    if(!index||formatted>=end)return;
    p=structure+formatted;
    while((UINTN)(p-structure)<end && *p) {
        if(current==index) {
            while((UINTN)(p-structure)<end&&*p&&n+1<cap) {
                UINT8 c=*p++; out[n++]=(c>=0x20&&c<=0x7e)?(CHAR8)c:'?';
            }
            out[n]=0; return;
        }
        while((UINTN)(p-structure)<end&&*p)++p;
        if((UINTN)(p-structure)+1>=end)return;
        ++p; ++current;
    }
}
static VOID AuditParseSmbiosTable(const UINT8 *table, UINTN length, AUDIT_INVENTORY *inv) {
    UINTN offset=0;
    if(!table||!inv||!length||length>SMBIOS_TABLE_MAX)return;
    while(offset+4<=length) {
        const UINT8 *s=table+offset; UINTN slen=s[1],p,end;
        UINT8 type=s[0];
        if(slen<4||slen>length-offset)return;
        p=offset+slen;
        while(p+1<length && !(table[p]==0&&table[p+1]==0))++p;
        if(p+1>=length)return;
        end=p+2;
        if(type==0&&slen>=6) {
            AuditSmbiosString(s,slen,end-offset,s[4],inv->bios_vendor,sizeof(inv->bios_vendor));
            AuditSmbiosString(s,slen,end-offset,s[5],inv->bios_version,sizeof(inv->bios_version));
        } else if(type==1&&slen>=6) {
            AuditSmbiosString(s,slen,end-offset,s[4],inv->manufacturer,sizeof(inv->manufacturer));
            AuditSmbiosString(s,slen,end-offset,s[5],inv->model,sizeof(inv->model));
        } else if(type==2&&slen>=6) {
            AuditSmbiosString(s,slen,end-offset,s[4],inv->board_manufacturer,sizeof(inv->board_manufacturer));
            AuditSmbiosString(s,slen,end-offset,s[5],inv->board_product,sizeof(inv->board_product));
        }
        offset=end;
        if(type==127)break;
    }
}
static VOID AuditCollectSmbios(EFI_SYSTEM_TABLE *st, AUDIT_INVENTORY *inv) {
    UINTN i;
    if(!st||!inv||!st->ConfigurationTable)return;
    for(i=0;i<st->NumberOfTableEntries;++i) {
        EFI_CONFIGURATION_TABLE *ct=&st->ConfigurationTable[i];
        const UINT8 *ep=(const UINT8 *)ct->VendorTable,*table=NULL;
        UINTN ep_len=0,table_len=0;
        if(!ep)continue;
        if(CompareMem(&ct->VendorGuid,&AuditSmbios3Guid,sizeof(EFI_GUID))==0) {
            UINT64 address=0; UINTN j;
            if(AsciiStrnCmp((const CHAR8 *)ep,"_SM3_",5)||ep[6]<0x18||ep[6]>0x20)continue;
            ep_len=ep[6]; if(!AuditChecksum(ep,ep_len))continue;
            table_len=(UINTN)ep[0x0c]|((UINTN)ep[0x0d]<<8)|((UINTN)ep[0x0e]<<16)|((UINTN)ep[0x0f]<<24);
            for(j=0;j<8;++j)address|=((UINT64)ep[0x10+j])<<(j*8);
            if(!address||address>(UINT64)(~(UINTN)0))continue;
            table=(const UINT8 *)(UINTN)address;
        } else if(CompareMem(&ct->VendorGuid,&AuditSmbiosGuid,sizeof(EFI_GUID))==0) {
            UINT32 address;
            if(AsciiStrnCmp((const CHAR8 *)ep,"_SM_",4)||ep[5]<0x1f||ep[5]>0x20)continue;
            ep_len=ep[5]; if(!AuditChecksum(ep,ep_len)||AsciiStrnCmp((const CHAR8 *)ep+0x10,"_DMI_",5)||!AuditChecksum(ep+0x10,0x0f))continue;
            table_len=(UINTN)ep[0x16]|((UINTN)ep[0x17]<<8);
            address=(UINT32)ep[0x18]|((UINT32)ep[0x19]<<8)|((UINT32)ep[0x1a]<<16)|((UINT32)ep[0x1b]<<24);
            if(!address)continue; table=(const UINT8 *)(UINTN)address;
        } else continue;
        if(table&&table_len&&table_len<=SMBIOS_TABLE_MAX)AuditParseSmbiosTable(table,table_len,inv);
    }
}
static BOOLEAN AuditPut(CHAR8 *out, UINTN *used, UINTN cap, CHAR8 c) {
    if(*used+1>=cap)return FALSE;out[(*used)++]=c;out[*used]=0;return TRUE;
}
static BOOLEAN AuditText(CHAR8 *out, UINTN *used, UINTN cap, const CHAR8 *s) {
    UINTN i;if(!s)return FALSE;for(i=0;s[i];++i)if(!AuditPut(out,used,cap,s[i]))return FALSE;return TRUE;
}
static BOOLEAN AuditJson(CHAR8 *out, UINTN *used, UINTN cap, const CHAR8 *s) {
    UINTN i;if(!AuditPut(out,used,cap,'"'))return FALSE;
    for(i=0;s&&s[i];++i){UINT8 c=(UINT8)s[i];
        if(c<0x20){static const CHAR8 hex[]="0123456789abcdef";if(!AuditText(out,used,cap,"\\u00"))return FALSE;if(!AuditPut(out,used,cap,hex[c>>4])||!AuditPut(out,used,cap,hex[c&15]))return FALSE;continue;}
        if(c=='"'||c=='\\')if(!AuditPut(out,used,cap,'\\'))return FALSE;
        if(!AuditPut(out,used,cap,(CHAR8)c))return FALSE;
    }
    return AuditPut(out,used,cap,'"');
}
static BOOLEAN AuditBuildPayload(const AUDIT_CONFIG *cfg, const EFI_TIME *t,
                                 const AUDIT_INVENTORY *inv, CHAR8 *out, UINTN cap, UINTN *length) {
    UINTN n=0,p=0; CHAR8 ts[40],id[64]; INTN tz;
    if(!cfg||!inv||!AuditValidTime(t)||!AuditGenerateId(t,id)||!out||!length||cap>AUDIT_BODY_MAX||cap<1024)return FALSE;
#define TXT(x) do{if(!AuditText(out,&n,cap,(x)))return FALSE;}while(0)
#define JS(x) do{if(!AuditJson(out,&n,cap,(x)))return FALSE;}while(0)
    ts[p++]=(CHAR8)('0'+(t->Year/1000)%10);ts[p++]=(CHAR8)('0'+(t->Year/100)%10);ts[p++]=(CHAR8)('0'+(t->Year/10)%10);ts[p++]=(CHAR8)('0'+t->Year%10);
    ts[p++]='-';ts[p++]=(CHAR8)('0'+t->Month/10);ts[p++]=(CHAR8)('0'+t->Month%10);ts[p++]='-';ts[p++]=(CHAR8)('0'+t->Day/10);ts[p++]=(CHAR8)('0'+t->Day%10);
    ts[p++]='T';ts[p++]=(CHAR8)('0'+t->Hour/10);ts[p++]=(CHAR8)('0'+t->Hour%10);ts[p++]=':';ts[p++]=(CHAR8)('0'+t->Minute/10);ts[p++]=(CHAR8)('0'+t->Minute%10);ts[p++]=':';ts[p++]=(CHAR8)('0'+t->Second/10);ts[p++]=(CHAR8)('0'+t->Second%10);
    tz=t->TimeZone;if(tz==0)ts[p++]='Z';else{UINTN off=(UINTN)(tz<0?-tz:tz);ts[p++]=tz<0?'-':'+';ts[p++]=(CHAR8)('0'+(off/60)/10);ts[p++]=(CHAR8)('0'+(off/60)%10);ts[p++]=':';ts[p++]=(CHAR8)('0'+(off%60)/10);ts[p++]=(CHAR8)('0'+(off%60)%10);}ts[p]=0;
    SetMem(out,cap,0);
    TXT("{\"device_id\":");JS(cfg->device_id);TXT(",\"audit_id\":");JS(id);TXT(",\"collected_at\":");JS(ts);
    TXT(",\"manufacturer\":");JS(inv->manufacturer);TXT(",\"model\":");JS(inv->model);
    TXT(",\"firmware_vendor\":");JS(inv->firmware_vendor);TXT(",\"firmware_version\":");JS(inv->firmware_version);
    TXT(",\"bios_vendor\":");JS(inv->bios_vendor);TXT(",\"bios_version\":");JS(inv->bios_version);
    TXT(",\"baseboard_manufacturer\":");JS(inv->board_manufacturer);TXT(",\"baseboard_product\":");JS(inv->board_product);
    TXT(",\"boot_mode\":\"UEFI\",\"cpu_model\":\"\",\"cpu_cores\":0,\"memory_bytes\":0,\"selectos_version\":\"native-dev\",\"disks\":[],\"boot_entries\":[{\"label\":");
    JS(inv->boot_label);TXT(",\"path\":");JS(inv->boot_path);TXT("}]}");
    *length=n;return n<=AUDIT_BODY_MAX;
#undef TXT
#undef JS
}
static BOOLEAN AuditWait(SELECTOS_HTTP_PROTOCOL *http, SELECTOS_HTTP_TOKEN *token,
                         EFI_EVENT timer, UINTN timeout_ms) {
    EFI_EVENT events[2]; UINTN index=0; EFI_STATUS st;
    events[0]=token->Event;events[1]=timer;
    st=uefi_call_wrapper(BS->SetTimer,3,timer,TimerRelative,(UINT64)timeout_ms*10000ULL);
    if(EFI_ERROR(st))return FALSE;
    st=uefi_call_wrapper(BS->WaitForEvent,3,2,events,&index);
    uefi_call_wrapper(BS->SetTimer,3,timer,TimerCancel,0);
    if(!EFI_ERROR(st)&&index==0)return !EFI_ERROR(token->Status);
    (void)uefi_call_wrapper(http->Cancel,2,http,token);
    (void)uefi_call_wrapper(BS->SetTimer,3,timer,TimerRelative,(UINT64)AUDIT_CANCEL_GRACE_MS*10000ULL);
    index=0;st=uefi_call_wrapper(BS->WaitForEvent,3,2,events,&index);
    (void)uefi_call_wrapper(BS->SetTimer,3,timer,TimerCancel,0);
    return FALSE;
}
static BOOLEAN AuditHttpSend(const AUDIT_CONFIG *cfg, const CHAR8 *body, UINTN body_len) {
    EFI_HANDLE *handles=NULL,child=NULL;UINTN count=0,i;
    EFI_STATUS st;SELECTOS_SERVICE_BINDING *binding=NULL;SELECTOS_HTTP_PROTOCOL *http=NULL;
    EFI_EVENT done=NULL,timer=NULL;BOOLEAN configured=FALSE,created=FALSE,ok=FALSE;
    SELECTOS_HTTP_CONFIG_DATA config;SELECTOS_HTTP_IPV4_ACCESS_POINT access;
    SELECTOS_HTTP_HEADER headers[4];CHAR8 host[32],content_length[16];CHAR16 url[128];
    SELECTOS_HTTP_REQUEST_DATA request_data;SELECTOS_HTTP_MESSAGE request_message;
    SELECTOS_HTTP_TOKEN request_token;SELECTOS_HTTP_RESPONSE_DATA response_data;
    SELECTOS_HTTP_MESSAGE response_message;SELECTOS_HTTP_TOKEN response_token;
    UINTN u=0;
    SetMem(&response_message,sizeof(response_message),0);
    st=uefi_call_wrapper(BS->LocateHandleBuffer,5,ByProtocol,&AuditHttpServiceGuid,NULL,&count,&handles);
    if(EFI_ERROR(st)||!handles||!count){AuditDiag(L"SELECTOS_AUDIT_HTTP_SERVICE_MISSING\\r\\n");return FALSE;}
    AuditDiag(L"SELECTOS_AUDIT_HTTP_SERVICE_FOUND\\r\\n");
    for(i=0;i<count;++i){
        binding=NULL;child=NULL;
        st=uefi_call_wrapper(BS->HandleProtocol,3,handles[i],&AuditHttpServiceGuid,(VOID **)&binding);
        if(EFI_ERROR(st)||!binding||!binding->CreateChild||!binding->DestroyChild)continue;
        st=uefi_call_wrapper(binding->CreateChild,2,binding,&child);
        if(EFI_ERROR(st)||!child)continue;
        created=TRUE;
        AuditDiag(L"SELECTOS_AUDIT_HTTP_CHILD_CREATED\\r\\n");
        st=uefi_call_wrapper(BS->HandleProtocol,3,child,&AuditHttpGuid,(VOID **)&http);
        if(EFI_ERROR(st)||!http)goto cleanup;
        SetMem(&access,sizeof(access),0);access.UseDefaultAddress=TRUE;
        SetMem(&config,sizeof(config),0);config.HttpVersion=SelectHttp11;config.TimeOutMillisec=AUDIT_HTTP_TIMEOUT_MS;
        config.LocalAddressIsIPv6=FALSE;config.AccessPoint.IPv4Node=&access;
        st=uefi_call_wrapper(http->Configure,2,http,&config);
        if(EFI_ERROR(st))goto cleanup;
        configured=TRUE;
        AuditDiag(L"SELECTOS_AUDIT_HTTP_CONFIGURED\\r\\n");
        break;
    }
    if(!created||!http)goto cleanup;
    st=uefi_call_wrapper(BS->CreateEvent,5,EVT_NOTIFY_SIGNAL,TPL_CALLBACK,NULL,NULL,&done);
    if(EFI_ERROR(st))goto cleanup;
    st=uefi_call_wrapper(BS->CreateEvent,5,EVT_TIMER,TPL_APPLICATION,NULL,NULL,&timer);
    if(EFI_ERROR(st))goto cleanup;
    AuditNumber((UINTN)body_len,content_length,sizeof(content_length));
    AsciiStrCpy(host,cfg->host);AsciiStrCat(host,":");AsciiStrCat(host,cfg->port);
    for(u=0;cfg->url[u]&&u+1<sizeof(url)/sizeof(url[0]);++u)url[u]=(CHAR16)(UINT8)cfg->url[u];url[u]=0;
    headers[0].FieldName="Host";headers[0].FieldValue=host;
    headers[1].FieldName="X-SelectOS-Audit-Token";headers[1].FieldValue=(CHAR8 *)cfg->token;
    headers[2].FieldName="Content-Type";headers[2].FieldValue="application/json";
    headers[3].FieldName="Content-Length";headers[3].FieldValue=content_length;
    SetMem(&request_data,sizeof(request_data),0);request_data.Method=SelectHttpPost;request_data.Url=url;
    SetMem(&request_message,sizeof(request_message),0);request_message.Data.Request=&request_data;
    request_message.HeaderCount=4;request_message.Headers=headers;request_message.BodyLength=body_len;request_message.Body=(VOID *)body;
    SetMem(&request_token,sizeof(request_token),0);request_token.Event=done;request_token.Message=&request_message;
    st=uefi_call_wrapper(http->Request,2,http,&request_token);
    if(EFI_ERROR(st)){AuditDiag(L"SELECTOS_AUDIT_HTTP_REQUEST_CALL_FAILED\\r\\n");goto cleanup;}
    if(!AuditWait(http,&request_token,timer,AUDIT_HTTP_TIMEOUT_MS)){AuditDiag(L"SELECTOS_AUDIT_HTTP_REQUEST_WAIT_FAILED\\r\\n");goto cleanup;}
    AuditDiag(L"SELECTOS_AUDIT_HTTP_REQUEST_DONE\\r\\n");
    SetMem(&response_data,sizeof(response_data),0);
    SetMem(&response_message,sizeof(response_message),0);response_message.Data.Response=&response_data;
    SetMem(&response_token,sizeof(response_token),0);response_token.Event=done;response_token.Message=&response_message;
    st=uefi_call_wrapper(http->Response,2,http,&response_token);
    if(EFI_ERROR(st)){AuditDiag(L"SELECTOS_AUDIT_HTTP_RESPONSE_CALL_FAILED\\r\\n");goto cleanup;}
    if(!AuditWait(http,&response_token,timer,AUDIT_HTTP_TIMEOUT_MS)){AuditDiag(L"SELECTOS_AUDIT_HTTP_RESPONSE_WAIT_FAILED\\r\\n");goto cleanup;}
    AuditDiag(L"SELECTOS_AUDIT_HTTP_RESPONSE_DONE\\r\\n");
    ok=response_data.StatusCode>=200&&response_data.StatusCode<300;
cleanup:
    if(configured)(void)uefi_call_wrapper(http->Configure,2,http,NULL);
    if(created&&binding&&child)(void)uefi_call_wrapper(binding->DestroyChild,2,binding,child);
    if(done)(void)uefi_call_wrapper(BS->CloseEvent,1,done);
    if(timer)(void)uefi_call_wrapper(BS->CloseEvent,1,timer);
    if(response_message.Headers)(void)uefi_call_wrapper(BS->FreePool,1,response_message.Headers);
    if(response_message.Body)(void)uefi_call_wrapper(BS->FreePool,1,response_message.Body);
    if(handles)(void)uefi_call_wrapper(BS->FreePool,1,handles);
    return ok;
}
BOOLEAN SelectOSAuditRun(EFI_HANDLE image, EFI_SYSTEM_TABLE *st, const CHAR8 *config_data,
                         UINTN config_len, const CHAR16 *label, const CHAR16 *path) {
    AUDIT_CONFIG cfg;AUDIT_INVENTORY inv;EFI_TIME now;CHAR8 *body=NULL;UINTN body_len=0;
    EFI_STATUS status;BOOLEAN ok=FALSE;
#ifdef SELECTOS_QEMU_TEST_DIAGNOSTICS
    AuditDiagTable=st;
#endif
    AuditDiag(L"SELECTOS_AUDIT_ENTER\\r\\n");
    if(!image||!st||!config_data){AuditDiag(L"SELECTOS_AUDIT_BAD_ARGUMENT\\r\\n");return FALSE;}
    if(!AuditParseConfig(config_data,config_len,&cfg)){AuditDiag(L"SELECTOS_AUDIT_CONFIG_INVALID\\r\\n");return FALSE;}
    AuditDiag(L"SELECTOS_AUDIT_CONFIG_VALID\\r\\n");
    SetMem(&inv,sizeof(inv),0);
    AuditFrom16(st->FirmwareVendor,inv.firmware_vendor,sizeof(inv.firmware_vendor));
    if(st->FirmwareRevision){CHAR8 major[16],minor[16];AuditNumber((st->FirmwareRevision>>16)&0xffff,major,sizeof(major));AuditNumber(st->FirmwareRevision&0xffff,minor,sizeof(minor));AsciiStrCpy(inv.firmware_version,major);AsciiStrCat(inv.firmware_version,".");AsciiStrCat(inv.firmware_version,minor);}
    AuditFrom16(label,inv.boot_label,sizeof(inv.boot_label));AuditFrom16(path,inv.boot_path,sizeof(inv.boot_path));
    AuditCollectSmbios(st,&inv);
    if(!inv.firmware_vendor[0])AsciiStrCpy(inv.firmware_vendor,"");
    if(!inv.firmware_version[0])AsciiStrCpy(inv.firmware_version,"");
    if(!st->RuntimeServices||!st->RuntimeServices->GetTime){AuditDiag(L"SELECTOS_AUDIT_RUNTIME_SERVICES_MISSING\\r\\n");return FALSE;}
    status=uefi_call_wrapper(st->RuntimeServices->GetTime,2,&now,NULL);
    if(EFI_ERROR(status)){AuditDiag(L"SELECTOS_AUDIT_GET_TIME_FAILED\\r\\n");return FALSE;}
    if(!AuditValidTime(&now)){AuditDiag(L"SELECTOS_AUDIT_TIME_INVALID\\r\\n");return FALSE;}
    AuditDiag(L"SELECTOS_AUDIT_TIME_VALID\\r\\n");
    status=uefi_call_wrapper(BS->AllocatePool,3,EfiBootServicesData,AUDIT_BODY_MAX,(VOID **)&body);
    if(EFI_ERROR(status)||!body){AuditDiag(L"SELECTOS_AUDIT_ALLOC_FAILED\\r\\n");return FALSE;}
    if(AuditBuildPayload(&cfg,&now,&inv,body,AUDIT_BODY_MAX,&body_len)) {
        AuditDiag(L"SELECTOS_AUDIT_PAYLOAD_BUILT\\r\\n");
        ok=AuditHttpSend(&cfg,body,body_len);
    } else AuditDiag(L"SELECTOS_AUDIT_PAYLOAD_BUILD_FAILED\\r\\n");
    (void)uefi_call_wrapper(BS->FreePool,1,body);
    return ok;
}
