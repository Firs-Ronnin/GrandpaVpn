#ifndef AppVersion
  #error AppVersion must be supplied by pack_release.sh
#endif
#ifndef PackageDir
  #define PackageDir "deployment\windows-amd64"
#endif
#ifndef NumericVersion
  #define NumericVersion AppVersion
#endif

[Setup]
AppId={{BA12C185-3DA1-47C4-B67A-C510B8C67D0D}
AppName=GrandpaVpn
AppVersion={#AppVersion}
AppPublisher=GrandpaVpn
VersionInfoVersion={#NumericVersion}.0
VersionInfoProductName=GrandpaVpn
VersionInfoDescription=GrandpaVpn Setup
SourceDir=..
OutputDir=deployment
OutputBaseFilename=GrandpaVpn-{#AppVersion}-windows-x64-setup
SetupIconFile=res\Throne.ico
UninstallDisplayIcon={app}\GrandpaVpn.exe
WizardStyle=modern
PrivilegesRequired=lowest
DefaultDirName={localappdata}\Programs\GrandpaVpn
DisableDirPage=yes
DisableProgramGroupPage=yes
UsePreviousLanguage=no
ArchitecturesAllowed=x64os
ArchitecturesInstallIn64BitMode=x64os
; Match src/main.cpp. Never kill a running tunnel to replace its binaries.
AppMutex=Local\GrandpaVpn-BA12C185-3DA1-47C4-B67A-C510B8C67D0D
SetupMutex=Local\GrandpaVpn-Setup-BA12C185-3DA1-47C4-B67A-C510B8C67D0D
CloseApplications=no
RestartApplications=no
ChangesAssociations=yes
Compression=lzma2/normal
SolidCompression=yes

[Languages]
Name: "ru"; MessagesFile: "compiler:Languages\Russian.isl"

[Messages]
SetupAppRunningError=%1 уже работает. Выберите «Выход» в меню значка рядом с часами и нажмите «ОК».%n%nЧтобы прервать установку, нажмите «Отмена».
UninstallAppRunningError=%1 уже работает. Выберите «Выход» в меню значка рядом с часами и нажмите «ОК».%n%nЧтобы прервать удаление, нажмите «Отмена».

[Files]
Source: "{#PackageDir}\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs

[Icons]
Name: "{userprograms}\GrandpaVpn"; Filename: "{app}\GrandpaVpn.exe"
Name: "{userdesktop}\GrandpaVpn"; Filename: "{app}\GrandpaVpn.exe"

[Registry]
Root: HKCU; Subkey: "Software\GrandpaVpn"; ValueType: string; ValueName: "InstallPath"; ValueData: "{app}"; Flags: uninsdeletevalue uninsdeletekeyifempty

[Run]
Filename: "{app}\GrandpaVpn.exe"; Description: "Открыть GrandpaVpn"; Flags: postinstall nowait skipifsilent

[Code]
function PrepareToInstall(var NeedsRestart: Boolean): String;
var
  Dir, Previous: String;
begin
  Result := '';
  Dir := RemoveBackslashUnlessRoot(ExpandConstant('{app}'));
  if (CompareText(ExtractFileName(Dir), 'GrandpaVpn') <> 0) or
     FileExists(Dir + '\Throne.exe') or FileExists(Dir + '\ThroneCore.exe') or
     FileExists(Dir + '\config\throne.db') then
    Result := 'Для установки нужна отдельная папка GrandpaVpn.'
  else if RegQueryStringValue(HKCU, 'Software\GrandpaVpn', 'InstallPath', Previous) and
          (CompareText(Previous, Dir) <> 0) then
    Result := 'Для обновления используйте прежнюю папку GrandpaVpn.';
end;

function PointsAtApp(const Key: String): Boolean;
var
  Command, Prefix: String;
begin
  Prefix := '"' + ExpandConstant('{app}\GrandpaVpn.exe') + '"';
  Result := RegQueryStringValue(HKCU, Key + '\shell\open\command', '', Command) and
    (CompareText(Copy(Command, 1, Length(Prefix)), Prefix) = 0);
end;

procedure RemoveOpenWith(const Ext: String);
begin
  RegDeleteValue(HKCU, 'Software\Classes\' + Ext + '\OpenWithProgids', 'GrandpaVpn.Config');
end;

procedure RemoveAssociations;
begin
  if PointsAtApp('Software\Classes\grandpavpn') then
    RegDeleteKeyIncludingSubkeys(HKCU, 'Software\Classes\grandpavpn');
  if PointsAtApp('Software\Classes\Applications\GrandpaVpn.exe') then
    RegDeleteKeyIncludingSubkeys(HKCU, 'Software\Classes\Applications\GrandpaVpn.exe');
  if PointsAtApp('Software\Classes\GrandpaVpn.Config') then
  begin
    RegDeleteKeyIncludingSubkeys(HKCU, 'Software\Classes\GrandpaVpn.Config');
    RemoveOpenWith('.json');
    RemoveOpenWith('.conf');
    RemoveOpenWith('.yaml');
    RemoveOpenWith('.yml');
  end;
end;

procedure CurUninstallStepChanged(Step: TUninstallStep);
var
  Code: Integer;
begin
  if Step <> usUninstall then Exit;
  { Run after confirmation but before removing any files. Keep the helper for a retry on failure. }
  if not Exec(ExpandConstant('{app}\GrandpaVpn.exe'), '--elevated-helper uninstall',
              ExpandConstant('{app}'), SW_HIDE, ewWaitUntilTerminated, Code) or (Code <> 0) then
  begin
    Log(Format('GrandpaVpn cleanup failed (%d)', [Code]));
    SuppressibleMsgBox('Не удалось удалить служебные задания. Повторите удаление и подтвердите запрос Windows. Если файл программы отсутствует, сначала переустановите GrandpaVpn.', mbError, MB_OK, IDOK);
    Abort;
  end;
  RemoveAssociations;
end;
