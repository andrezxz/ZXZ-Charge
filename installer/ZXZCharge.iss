#define AppVersion "2.1.2"
[Setup]
AppId={{7BE4D08B-5908-46F8-B8B5-6D81DFEFEB18}
AppName=ZXZ Charge
AppVersion={#AppVersion}
AppVerName=ZXZ Charge {#AppVersion}
VersionInfoVersion={#AppVersion}.0
VersionInfoProductName=ZXZ Charge
VersionInfoDescription=Instalador do ZXZ Charge
AppPublisher=ZXZ Charge
DefaultDirName={localappdata}\Programs\ZXZ Charge
DefaultGroupName=ZXZ Charge
DisableProgramGroupPage=yes
AllowNoIcons=yes
DisableWelcomePage=no
DisableReadyPage=no
WizardStyle=modern
UsePreviousAppDir=yes
PrivilegesRequired=lowest
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
MinVersion=10.0
OutputBaseFilename=Instalar ZXZ Charge {#AppVersion} x64
OutputDir=..\dist
SetupIconFile=..\res\app.ico
UninstallDisplayIcon={app}\ZXZCharge.exe
UninstallDisplayName=ZXZ Charge
CloseApplications=yes
CloseApplicationsFilter=ZXZCharge.exe
RestartApplications=no
Compression=lzma2
SolidCompression=yes

[Languages]
Name: "ptBR"; MessagesFile: "compiler:Languages\BrazilianPortuguese.isl"

[Tasks]
Name: "desktopicon"; Description: "Criar atalho na área de trabalho"; GroupDescription: "Atalhos"
Name: "startup"; Description: "Iniciar o ZXZ Charge com o Windows"; GroupDescription: "Inicialização"

[Files]
Source: "..\ZXZCharge.exe"; DestDir: "{app}"; Flags: ignoreversion
Source: "..\extension\*"; DestDir: "{app}\extension"; Flags: ignoreversion
Source: "..\LICENSE"; DestDir: "{app}"; DestName: "LICENSE.txt"; Flags: ignoreversion
Source: "..\README.md"; DestDir: "{app}"; Flags: ignoreversion
Source: "Leia-me.txt"; DestDir: "{app}"; Flags: ignoreversion
Source: "..\codigo-fonte.zip"; DestDir: "{app}"; Flags: ignoreversion

[Icons]
Name: "{group}\ZXZ Charge"; Filename: "{app}\ZXZCharge.exe"; Parameters: "--panel"; WorkingDir: "{app}"
Name: "{group}\Guia do ZXZ Charge"; Filename: "{app}\Leia-me.txt"
Name: "{userdesktop}\ZXZ Charge"; Filename: "{app}\ZXZCharge.exe"; Parameters: "--panel"; WorkingDir: "{app}"; Tasks: desktopicon

[Registry]
Root: HKCU; Subkey: "Software\Microsoft\Windows\CurrentVersion\Run"; ValueType: string; ValueName: "ZXZCharge"; ValueData: """{app}\ZXZCharge.exe"""; Tasks: startup

[Run]
Filename: "{app}\ZXZCharge.exe"; Parameters: "--panel"; Description: "Abrir o ZXZ Charge"; Flags: nowait postinstall skipifsilent

[UninstallRun]
Filename: "{app}\ZXZCharge.exe"; Parameters: "--quit"; Flags: runhidden waituntilterminated skipifdoesntexist; RunOnceId: "CloseZXZCharge"; Check: InstalledAppRunning

[Code]
function InstalledAppRunning: Boolean;
var
  Locator, Service: Variant;
  Processes: Variant;
  Process: Variant;
  Index: Integer;
begin
  Result := False;
  try
    Locator := CreateOleObject('WbemScripting.SWbemLocator');
    Service := Locator.ConnectServer('.', 'root\CIMV2');
    Processes := Service.ExecQuery(
      'SELECT ExecutablePath FROM Win32_Process WHERE Name = ''ZXZCharge.exe''');
    for Index := 0 to Processes.Count - 1 do begin
      Process := Processes.ItemIndex(Index);
      if CompareText(Process.ExecutablePath, ExpandConstant('{app}\ZXZCharge.exe')) = 0 then begin
        Result := True;
        Exit;
      end;
    end;
  except
    Log('Não foi possível verificar a instância do ZXZ Charge.');
  end;
end;

procedure RemoveOwnStartup;
var
  Path: String;
  Key: String;
begin
  Key := 'Software\Microsoft\Windows\CurrentVersion\Run';
  if RegQueryStringValue(HKCU, Key, 'ZXZCharge', Path) and
    (CompareText(Path, '"' + ExpandConstant('{app}\ZXZCharge.exe') + '"') = 0) then
    RegDeleteValue(HKCU, Key, 'ZXZCharge');
end;

procedure CurStepChanged(CurStep: TSetupStep);
begin
  if (CurStep = ssPostInstall) and not WizardIsTaskSelected('startup') then
    RemoveOwnStartup;
end;

procedure CurUninstallStepChanged(CurUninstallStep: TUninstallStep);
begin
  if CurUninstallStep = usUninstall then
    RemoveOwnStartup;
end;

