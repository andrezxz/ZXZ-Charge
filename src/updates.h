#pragma once
#include <windows.h>
#include <winhttp.h>
#include <string>
namespace updates {
constexpr DWORD current = (2u<<20)|(1u<<10)|1u;
inline std::wstring project, page;
inline bool restricted=false;
inline bool Configure() {
    wchar_t name[40]{};
    DWORD size=sizeof(name),mode=0,cb=sizeof(mode);
    const auto key=L"Software\\ZXZCharge";
    if(RegGetValueW(HKEY_CURRENT_USER,key,L"ReleaseOwner",RRF_RT_REG_SZ,nullptr,name,&size)!=ERROR_SUCCESS) return false;
    std::wstring owner=name;
    if(owner.empty() || owner.find_first_not_of(L"abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-")!=std::wstring::npos) return false;
    RegGetValueW(HKEY_CURRENT_USER,key,L"PrivateChannel",RRF_RT_REG_DWORD,nullptr,&mode,&cb);
    restricted=mode!=0;
    project=owner+L"/ZXZ-Charge";
    page=L"https://github.com/"+project+L"/releases/latest";
    return true;
}
constexpr UINT done = WM_APP + 14;
constexpr UINT timer = 73;
constexpr ULONGLONG day = 86400000ULL;

inline DWORD Parse(const std::string& body) {
    size_t i=body.find("\"tag_name\"");
    if(i==std::string::npos) return 0;
    i=body.find_first_not_of(" \r\n\t",i+10);
    if(i>=body.size() || body[i++]!=':') return 0;
    i=body.find_first_not_of(" \r\n\t",i);
    if(i>=body.size() || body.compare(i,2,"\"v")) return 0;
    i+=2;
    DWORD value=0;
    for(int part=0;part<3;++part){
        int n=0;
        size_t start=i;
        while(i<body.size() && body[i]>='0' && body[i]<='9'){
            n=n*10+body[i++]-'0';
            if(i-start>3) return 0;
        }
        if(start==i || i>=body.size() || body[i++]!=(part==2?'"':'.')) return 0;
        value=(value<<10)|n;
    }
    return value;
}
inline std::wstring Format(DWORD n) {
    return std::to_wstring(n>>20)+L"."+std::to_wstring((n>>10)&1023)+L"."+std::to_wstring(n&1023);
}
struct Http {
    HINTERNET h;
    ~Http(){if(h) WinHttpCloseHandle(h);}
};
// Private channels use the existing Git installation. Never read or store its credentials.
inline DWORD PrivateLatest() {
    const wchar_t* git=L"C:\\Program Files\\Git\\cmd\\git.exe";
    std::wstring cmd=std::wstring(L"\"")+git+L"\" -c credential.interactive=false ls-remote --tags --refs https://github.com/"+project+L".git refs/tags/v*";
    SECURITY_ATTRIBUTES attrs{sizeof(attrs),nullptr,TRUE};
    HANDLE reader,writer;
    if(!CreatePipe(&reader,&writer,&attrs,0)) return 0;
    SetHandleInformation(reader,HANDLE_FLAG_INHERIT,0);
    STARTUPINFOW si{sizeof(si)};
    si.dwFlags=STARTF_USESTDHANDLES;
    si.hStdOutput=writer;
    PROCESS_INFORMATION process{};
    BOOL ok=CreateProcessW(git,cmd.data(),nullptr,nullptr,TRUE,CREATE_NO_WINDOW,nullptr,L"C:\\Program Files\\Git",&si,&process);
    CloseHandle(writer);
    if(!ok){CloseHandle(reader);return 0;}
    CloseHandle(process.hThread);
    std::string data;
    ULONGLONG stop=GetTickCount64()+30000;
    DWORD exitCode=1;
    while(GetTickCount64()<stop && data.size()<256*1024){
        DWORD count=0;
        char buffer[4096];
        if(PeekNamedPipe(reader,nullptr,0,nullptr,&count,nullptr) && count){
            if(!ReadFile(reader,buffer,count>sizeof(buffer)?sizeof(buffer):count,&count,nullptr)) break;
            data.append(buffer,count);
        } else if(WaitForSingleObject(process.hProcess,100)==WAIT_OBJECT_0){
            if(PeekNamedPipe(reader,nullptr,0,nullptr,&count,nullptr) && count) continue;
            GetExitCodeProcess(process.hProcess,&exitCode);
            break;
        }
    }
    CloseHandle(reader);
    CloseHandle(process.hProcess);
    if(exitCode) return 0;
    DWORD latest=0;
    size_t at=0;
    while((at=data.find("\trefs/tags/v",at))!=std::string::npos){
        at+=11;
        auto tag=data.substr(at,data.find_first_of("\r\n",at)-at);
        if(tag.find_first_not_of("v0123456789.")!=std::string::npos) continue;
        DWORD n=Parse("\"tag_name\":\""+tag+"\"");
        if(n>latest) latest=n;
    }
    return latest;
}
inline DWORD Latest() {
    if(project.empty()) return 0;
    if(restricted) return PrivateLatest();
    Http session{WinHttpOpen(L"ZXZ-Charge/2.1.1",WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,nullptr,nullptr,0)};
    if(!session.h || !WinHttpSetTimeouts(session.h,4000,4000,4000,5000)) return 0;
    Http host{WinHttpConnect(session.h,L"api.github.com",INTERNET_DEFAULT_HTTPS_PORT,0)};
    if(!host.h) return 0;
    Http request{WinHttpOpenRequest(host.h,L"GET",(L"/repos/"+project+L"/releases/latest").c_str(),nullptr,nullptr,nullptr,WINHTTP_FLAG_SECURE)};
    DWORD deny=WINHTTP_OPTION_REDIRECT_POLICY_NEVER;
    if(!request.h || !WinHttpSetOption(request.h,WINHTTP_OPTION_REDIRECT_POLICY,&deny,sizeof(deny)) ||
       !WinHttpSendRequest(request.h,nullptr,0,nullptr,0,0,0) || !WinHttpReceiveResponse(request.h,nullptr)) return 0;
    DWORD status=0, size=sizeof(status);
    if(!WinHttpQueryHeaders(request.h,WINHTTP_QUERY_STATUS_CODE|WINHTTP_QUERY_FLAG_NUMBER,nullptr,&status,&size,nullptr) || status!=200) return 0;
    std::string body;
    char chunk[4096];
    for(int i=0;i<64;i++){
        DWORD got=0;
        if(!WinHttpReadData(request.h,chunk,sizeof(chunk),&got)) return 0;
        if(!got) return Parse(body);
        body.append(chunk,got);
        if(auto version=Parse(body)) return version;
    }
    return 0;
}
inline DWORD WINAPI Check(void* target) {
    PostMessageW(static_cast<HWND>(target),done,Latest(),0);
    return 0;
}
inline ULONGLONG Now() {
    FILETIME t;
    GetSystemTimeAsFileTime(&t);
    return ((ULONGLONG(t.dwHighDateTime)<<32)|t.dwLowDateTime)/10000;
}
inline DWORD Delay(ULONGLONG now, ULONGLONG last) {
    return last<=now && now-last<day ? DWORD(day-(now-last)) : 0;
}
}

