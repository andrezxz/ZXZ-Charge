// Only the main window touches preferences and notification state.
bool daily=true, manualCheck=false;
HANDLE checking=nullptr;
DWORD available=0;
void ScheduleCheck(){
    KillTimer(g_hwnd,updates::timer);
    if(!daily || updates::project.empty()) return;
    ULONGLONG last=0;
    DWORD bytes=sizeof(last);
    RegGetValueW(HKEY_CURRENT_USER,kSettingsKey,L"LastGitHubCheck",RRF_RT_REG_QWORD,nullptr,&last,&bytes);
    auto delay=updates::Delay(updates::Now(),last);
    SetTimer(g_hwnd,updates::timer,delay?delay:45000,nullptr);
}
void StartCheck(bool manual){
    manualCheck=manualCheck || manual;
    if(checking) return;
    checking=CreateThread(nullptr,0,updates::Check,g_hwnd,0,nullptr);
    if(!checking){PostMessageW(g_hwnd,updates::done,0,0);return;}
    auto stamp=updates::Now();
    RegSetKeyValueW(HKEY_CURRENT_USER,kSettingsKey,L"LastGitHubCheck",REG_QWORD,&stamp,sizeof(stamp));
    if(daily) SetTimer(g_hwnd,updates::timer,DWORD(updates::day),nullptr);
}
void FinishCheck(DWORD version){
    if(checking){CloseHandle(checking);checking=nullptr;}
    bool manual=manualCheck;
    manualCheck=false;
    if(version) available=version>updates::current?version:0;
    if(!version || version<=updates::current){
        if(manual) MessageBoxW(g_hwnd,version?L"Você já usa a versão mais recente do ZXZ Charge.":L"Não foi possível consultar o GitHub. Tente novamente mais tarde.",kAppName,MB_TOPMOST|MB_OK);
        return;
    }
    auto text=L"ZXZ Charge "+updates::Format(version)+L" disponível";
    if(manual){
        if(MessageBoxW(g_hwnd,(text+L".\n\nAbrir a página oficial de download no GitHub?").c_str(),kAppName,MB_YESNO|MB_TOPMOST)==IDYES)
            ShellExecuteW(nullptr,L"open",updates::page.c_str(),nullptr,nullptr,SW_SHOWNORMAL);
    } else if(daily && AlertsAllowedNow()){
        NOTIFYICONDATAW n{sizeof(n)};
        n.hWnd=g_hwnd;
        n.uID=PLACEHOLDER_ID;
        if(!g_placeholder) for(auto& it:g_entries) if(it.second.added){n.uID=it.second.uid;break;}
        n.uFlags=NIF_INFO;
        n.dwInfoFlags=NIIF_INFO|NIIF_NOSOUND|NIIF_RESPECT_QUIET_TIME;
        wcscpy_s(n.szInfoTitle,text.c_str());
        wcscpy_s(n.szInfo,L"Abra o menu do ZXZ Charge para acessar o download.");
        Shell_NotifyIconW(NIM_MODIFY,&n);
    }
}

