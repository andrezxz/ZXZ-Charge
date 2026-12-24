// Included in main.cpp, after the tray and panel helpers.
constexpr UINT kChange = WM_APP + 12;
const wchar_t* profileKey = L"Software\\ZXZCharge\\Games";
struct Game { std::wstring exe; int hz; };
SRWLOCK profileLock = SRWLOCK_INIT;
std::vector<Game> games{{L"cs2.exe",0}};
bool notices = true;
bool inputReady = false;
ULONGLONG started = 0, lastTick = 0, resultUntil = 0;
int peak = 0;
std::wstring result;

int ResolveGame(const std::wstring& exe, int valorant, bool limited) {
    int hz = valorant ? 1000 : 0;
    if (valorant && !_wcsicmp(exe.c_str(),L"VALORANT-Win64-Shipping.exe")) hz = valorant;
    else for (auto& game:games) {
        if (game.hz && !hz) hz = 1000;
        if (game.hz && !_wcsicmp(exe.c_str(),game.exe.c_str())) { hz = game.hz; break; }
    }
    return hz && limited ? 1000 : hz;
}
int CurrentTarget() {
    int v = g_valorantHz.load();
    AcquireSRWLockShared(&profileLock);
    bool enabled = ResolveGame(L"",v,false)!=0;
    ReleaseSRWLockShared(&profileLock);
    if (!enabled) return 0;
    auto exe = delux_polling::ForegroundGame();
    AcquireSRWLockShared(&profileLock);
    int hz = ResolveGame(exe,v,savePower && lowCharge);
    ReleaseSRWLockShared(&profileLock);
    return hz;
}
int Choice(const wchar_t* name,int count,int fallback=0) {
    DWORD n=0, size=4;
    return RegGetValueW(HKEY_CURRENT_USER,kSettingsKey,name,RRF_RT_REG_DWORD,nullptr,&n,&size)==ERROR_SUCCESS && n<DWORD(count) ? int(n) : fallback;
}
void LoadExtras() {
    style::theme=Choice(L"Palette",4);
    style::fields=Choice(L"Fields",3);
    style::size=Choice(L"IndicatorSize",3,1);
    savePower=LoadBoolSetting(L"PowerLimit",false);
    notices=LoadBoolSetting(L"RateNotice",true);
    HKEY key;
    if(RegOpenKeyExW(HKEY_CURRENT_USER,profileKey,0,KEY_QUERY_VALUE,&key)!=ERROR_SUCCESS) return;
    for(DWORD i=0;i<64 && games.size()<40;i++){
        wchar_t exe[260]{};
        DWORD len=260, bytes=4, type=0, hz=0;
        LONG err=RegEnumValueW(key,i,exe,&len,nullptr,&type,(BYTE*)&hz,&bytes);
        if(err==ERROR_NO_MORE_ITEMS) break;
        if(err || type!=REG_DWORD || bytes!=4 || !hz || !delux_polling::FindOption(hz)) continue;
        if(!_wcsicmp(exe,L"cs2.exe")) games[0].hz=hz;
        else games.push_back({exe,int(hz)});
    }
    RegCloseKey(key);
}
void Profile(std::wstring exe,int hz) {
    LONG err=hz ? RegSetKeyValueW(HKEY_CURRENT_USER,profileKey,exe.c_str(),REG_DWORD,&hz,4)
                : RegDeleteKeyValueW(HKEY_CURRENT_USER,profileKey,exe.c_str());
    if(err && !(err==ERROR_FILE_NOT_FOUND && !hz)){
        MessageBoxW(g_hwnd,L"Não foi possível salvar o perfil.",kAppName,MB_ICONERROR); return;
    }
    AcquireSRWLockExclusive(&profileLock);
    auto it=std::find_if(games.begin(),games.end(),[&](auto& game){return !_wcsicmp(game.exe.c_str(),exe.c_str());});
    if(it==games.end()) { if(hz) games.push_back({exe,hz}); }
    else if(hz || it==games.begin()) it->hz=hz;
    else games.erase(it);
    ReleaseSRWLockExclusive(&profileLock);
    SetEvent(g_rateEvent);
}
void ExtraMenu(HMENU menu) {
    HMENU profiles=CreatePopupMenu();
    for(UINT i=0;i<games.size();i++) {
        HMENU rates=CreatePopupMenu();
        UINT id=500+5*i;
        for(auto option:delux_polling::kOptions)
            AppendMenuW(rates, MF_STRING|(option.hz==games[i].hz?MF_CHECKED:0),id++,
                        !option.hz && i ? L"Remover perfil" : option.label);
        auto name=MenuText(i?games[i].exe:L"Counter-Strike 2")+L"   ·   "+delux_polling::FindOption(games[i].hz)->label;
        AppendMenuW(profiles,MF_POPUP,(UINT_PTR)rates,name.c_str());
    }
    AppendMenuW(profiles,MF_STRING|(games.size()>=40?MF_GRAYED:0),400,L"Adicionar jogo (.exe)…");
    AppendMenuW(menu,MF_POPUP,(UINT_PTR)profiles,L"Outros jogos");
    HMENU visual=CreatePopupMenu();
    auto group=[&](const wchar_t* title,UINT id,int selected,std::initializer_list<const wchar_t*> items){
        HMENU choices=CreatePopupMenu();
        for(auto label:items) AppendMenuW(choices,MF_STRING|(selected--==0?MF_CHECKED:0),id++,label);
        AppendMenuW(visual,MF_POPUP,(UINT_PTR)choices,title);
    };
    group(L"Tema",410,style::theme,{L"Roxo",L"Preto",L"Branco",L"Vermelho"});
    group(L"Tamanho na barra",420,style::size,{L"Pequeno",L"Médio",L"Grande"});
    group(L"Mostrar na barra",430,style::fields,{L"Bateria e frequência",L"Bateria",L"Frequência do mouse"});
    AppendMenuW(menu,MF_POPUP,(UINT_PTR)visual,L"Aparência");
    AppendMenuW(menu,MF_STRING|(savePower?MF_CHECKED:0),401,L"Limitar a 1.000 Hz com bateria ≤ 20%");
    AppendMenuW(menu,MF_STRING|(notices?MF_CHECKED:0),402,L"Avisar ao mudar a frequência");
    HMENU updatesMenu=CreatePopupMenu();
    if(!updates::project.empty()) AppendMenuW(updatesMenu,MF_STRING|(checking?MF_GRAYED:0),404,checking?L"Consultando…":L"Verificar agora no GitHub");
    if(!updates::project.empty()) AppendMenuW(updatesMenu,MF_STRING|(daily?MF_CHECKED:0),405,L"Verificar uma vez por dia");
    AppendMenuW(updatesMenu,MF_STRING,403,L"Comparar com instalador local…");
    if(available) AppendMenuW(updatesMenu,MF_STRING,406,L"Abrir download no GitHub");
    std::wstring title=available?L"Atualização disponível · "+updates::Format(available):L"Atualizações";
    AppendMenuW(menu,MF_POPUP,(UINT_PTR)updatesMenu,title.c_str());
}
std::wstring CompareVersion(const wchar_t* path) {
    DWORD dummy=0, bytes=GetFileVersionInfoSizeW(path,&dummy);
    std::vector<BYTE> data(bytes);
    VS_FIXEDFILEINFO* info=nullptr;
    UINT size=0;
    if(!bytes || !GetFileVersionInfoW(path,0,bytes,data.data()) ||
       !VerQueryValueW(data.data(),L"\\",(void**)&info,&size) || size<sizeof(*info))
        return L"Arquivo sem versão válida.";
    struct Lang {WORD id,cp;};
    Lang* lang=nullptr;
    if(!VerQueryValueW(data.data(),L"\\VarFileInfo\\Translation",(void**)&lang,&size)||size<sizeof(Lang)) return L"Produto desconhecido.";
    wchar_t key[100], *name=nullptr;
    swprintf(key,100,L"\\StringFileInfo\\%04x%04x\\ProductName",lang->id,lang->cp);
    if(!VerQueryValueW(data.data(),key,(void**)&name,&size) || !wcsstr(name,L"ZXZ Charge")) return L"Selecione um instalador do ZXZ Charge.";
    DWORD ms=info->dwFileVersionMS,ls=info->dwFileVersionLS;
    auto version=std::to_wstring(HIWORD(ms))+L"."+std::to_wstring(LOWORD(ms))+L"."+std::to_wstring(HIWORD(ls));
    return L"Versão atual  2.1.2\nArquivo  "+version+L"\n\n"+(ms>0x20001 || (ms==0x20001 && ls>131072) ? L"Há uma versão mais recente." : L"O arquivo não é mais recente.");
}
void PickFile(bool update) {
    wchar_t path[MAX_PATH]{};
    OPENFILENAMEW dialog{sizeof(dialog)};
    dialog.hwndOwner=g_hwnd;
    dialog.lpstrFile=path;
    dialog.nMaxFile=MAX_PATH;
    dialog.lpstrTitle=update?L"Comparar com instalador do ZXZ Charge":L"Selecione o executável do jogo";
    dialog.lpstrFilter=L"Aplicativo (*.exe)\0*.exe\0";
    dialog.Flags=OFN_FILEMUSTEXIST|OFN_NOCHANGEDIR|OFN_EXPLORER;
    if(!GetOpenFileNameW(&dialog)) return;
    if(update) { MessageBoxW(g_hwnd,CompareVersion(path).c_str(),kAppName,MB_OK|MB_TOPMOST); return; }
    auto exe=PathFindFileNameW(path);
    HMENU menu=CreatePopupMenu();
    UINT id=1;
    for(auto opt:delux_polling::kOptions) if(opt.hz) AppendMenuW(menu,MF_STRING,id++,opt.label);
    POINT pt; GetCursorPos(&pt);
    SetForegroundWindow(g_hwnd);
    UINT choice=TrackPopupMenu(menu,TPM_RETURNCMD|TPM_NONOTIFY,pt.x,pt.y,0,g_hwnd,nullptr);
    DestroyMenu(menu);
    if(!choice) return;
    int hz=delux_polling::kOptions[choice-1].hz;
    if(!_wcsicmp(exe,L"VALORANT-Win64-Shipping.exe")) SetValorantRate(hz);
    else Profile(exe,hz);
}
bool ExtraCommand(UINT cmd) {
    if(cmd>=500 && cmd<500+games.size()*5) Profile(games[(cmd-500)/5].exe,delux_polling::kOptions[(cmd-500)%5].hz);
    else if(cmd==400 || cmd==403) PickFile(cmd==403);
    else if(cmd==404) StartCheck(true);
    else if(cmd==405){ daily=!daily; SaveBoolSetting(L"DailyGitHub",daily); ScheduleCheck(); }
    else if(cmd==406) ShellExecuteW(nullptr,L"open",updates::page.c_str(),nullptr,nullptr,SW_SHOWNORMAL);
    else if(cmd==401){ savePower=!savePower; SaveBoolSetting(L"PowerLimit",savePower); SetEvent(g_rateEvent); }
    else if(cmd==402){ notices=!notices; SaveBoolSetting(L"RateNotice",notices); }
    else if(cmd>=410 && cmd<=432){
        auto save=[](const wchar_t* key,int n){RegSetKeyValueW(HKEY_CURRENT_USER,kSettingsKey,key,REG_DWORD,&n,4);};
        if(cmd<420) save(L"Palette",style::theme=cmd-410);
        else if(cmd<430) save(L"IndicatorSize",style::size=cmd-420);
        else save(L"Fields",style::fields=cmd-430);
        widget::SetLightTheme(g_lightTaskbar);
        panel::SetRate(g_valorantHz.load());
    } else return false;
    return true;
}
void Diagnostic(bool click=false) {
    if(!panel::IsOpen()){style::running=g_mousePolling.testing=false; resultUntil=0; return;}
    auto now=GetTickCount64();
    if(click){
        style::running=g_mousePolling.testing=!style::running && inputReady;
        g_mousePolling.testVid=delux_polling::kVendor;
        g_mousePolling.testPid=delux_polling::kReceiver;
        started=lastTick=now;
        peak=g_mousePolling.movements=0;
        resultUntil=0;
    }
    std::wstring status;
    int applied=g_appliedRate.load();
    if(style::running) {
        if(now-lastTick>=400){
            peak=std::max(peak,int(g_mousePolling.movements*1000ULL/(now-lastTick)));
            g_mousePolling.movements=0;
            lastTick=now;
        }
        if(now-started>=5000){
            style::running=g_mousePolling.testing=false;
            resultUntil=now+10000;
            result=peak?L"Pico medido · "+std::to_wstring(peak)+L" eventos/s":L"Sem movimento do DELUX";
        } else status=L"Mova o DELUX em círculos · "+std::to_wstring(5-(now-started)/1000)+L" s";
    }
    if(!style::running){
        if(now<resultUntil) status=result;
        else if(!inputReady) status=L"Entrada do mouse indisponível";
        else if(applyFailed) status=L"Falha ao enviar · confira o receptor";
        else if(applied) status=std::wstring(savePower && lowCharge?L"Economia":L"Enviado ao receptor")+L" · "+delux_polling::FindOption(applied)->label;
        else status=receiverSeen ? L"DELUX conectado · modo manual" : L"DELUX 8K não detectado";
    }
    if(style::status!=status || click){
        style::status=status;
        panel::SetRate(g_valorantHz.load());
    }
}
void NotifyRate(int hz){
    if(!notices || !AlertsAllowedNow()) return;
    NOTIFYICONDATAW n{sizeof(n)};
    n.hWnd=g_hwnd; n.uID=PLACEHOLDER_ID;
    if(!g_placeholder) for(auto& item:g_entries) if(item.second.added){n.uID=item.second.uid;break;}
    n.uFlags=NIF_INFO;
    n.dwInfoFlags=NIIF_INFO|NIIF_NOSOUND|NIIF_RESPECT_QUIET_TIME;
    wcscpy_s(n.szInfoTitle,L"ZXZ Charge");
    wcscpy_s(n.szInfo,delux_polling::FindOption(hz)->label);
    Shell_NotifyIconW(NIM_MODIFY,&n);
}

