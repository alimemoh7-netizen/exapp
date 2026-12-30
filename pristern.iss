; ملف تثبيت Pristern (يبنى بـ Inno Setup داخل GitHub Actions)
#define AppVersion "2.5"

[Setup]
AppId={{7C1E5B7A-3D4F-4B8E-9A52-6F0C2E9D1A84}
AppName=Pristern
AppVersion={#AppVersion}
AppPublisher=Pristern
DefaultDirName={autopf}\Pristern
DefaultGroupName=Pristern
DisableProgramGroupPage=yes
; تثبيت للمستخدم الحالي دون صلاحيات المدير
PrivilegesRequired=lowest
OutputDir=.
OutputBaseFilename=PristernSetup
SetupIconFile=pristern.ico
UninstallDisplayIcon={app}\PristernIDLE.exe
WizardStyle=modern
Compression=lzma2
SolidCompression=yes
ChangesEnvironment=yes
ChangesAssociations=yes

[Languages]
Name: "english"; MessagesFile: "compiler:Default.isl"
#if FileExists(CompilerPath + "Languages\Arabic.isl")
Name: "arabic"; MessagesFile: "compiler:Languages\Arabic.isl"
#endif

[Tasks]
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"
Name: "addpath"; Description: "Add pristern to PATH (run it from any terminal)"
Name: "associate"; Description: "Open .ptn files with PristernIDLE"

[Files]
Source: "pristern.exe"; DestDir: "{app}"; Flags: ignoreversion
Source: "PristernIDLE.exe"; DestDir: "{app}"; Flags: ignoreversion
Source: "PristernApp.exe"; DestDir: "{app}"; Flags: ignoreversion skipifsourcedoesntexist
Source: "libs\*.ptn"; DestDir: "{app}\libs"; Flags: ignoreversion
Source: "GUIDE.md"; DestDir: "{app}"; Flags: ignoreversion skipifsourcedoesntexist
Source: "examples\*.ptn"; DestDir: "{app}\examples"; Flags: ignoreversion skipifsourcedoesntexist

[Icons]
Name: "{group}\PristernIDLE"; Filename: "{app}\PristernIDLE.exe"
Name: "{group}\Uninstall Pristern"; Filename: "{uninstallexe}"
Name: "{autodesktop}\PristernIDLE"; Filename: "{app}\PristernIDLE.exe"; Tasks: desktopicon

[Registry]
Root: HKA; Subkey: "Software\Classes\.ptn"; ValueType: string; ValueName: ""; ValueData: "Pristern.File"; Flags: uninsdeletevalue uninsdeletekeyifempty; Tasks: associate
Root: HKA; Subkey: "Software\Classes\Pristern.File"; ValueType: string; ValueName: ""; ValueData: "Pristern program"; Flags: uninsdeletekey; Tasks: associate
Root: HKA; Subkey: "Software\Classes\Pristern.File\DefaultIcon"; ValueType: string; ValueName: ""; ValueData: """{app}\PristernIDLE.exe"",0"; Tasks: associate
Root: HKA; Subkey: "Software\Classes\Pristern.File\shell\open\command"; ValueType: string; ValueName: ""; ValueData: """{app}\PristernIDLE.exe"" ""%1"""; Tasks: associate

[Run]
Filename: "{app}\PristernIDLE.exe"; Description: "{cm:LaunchProgram,PristernIDLE}"; Flags: nowait postinstall skipifsilent

[Code]
// إضافة مجلد البرنامج إلى PATH المستخدم، وإزالته عند الحذف
procedure ChangePath(Add: Boolean);
var
  Paths, Entry, Rest, Item, Joined: String;
  P: Integer;
begin
  Entry := ExpandConstant('{app}');
  if not RegQueryStringValue(HKEY_CURRENT_USER, 'Environment', 'Path', Paths) then
    Paths := '';
  Rest := Paths;
  Joined := '';
  while Rest <> '' do
  begin
    P := Pos(';', Rest);
    if P = 0 then
    begin
      Item := Rest;
      Rest := '';
    end
    else
    begin
      Item := Copy(Rest, 1, P - 1);
      Delete(Rest, 1, P);
    end;
    if (Item <> '') and (CompareText(Item, Entry) <> 0) then
    begin
      if Joined <> '' then
        Joined := Joined + ';';
      Joined := Joined + Item;
    end;
  end;
  if Add then
  begin
    if Joined <> '' then
      Joined := Joined + ';';
    Joined := Joined + Entry;
  end;
  RegWriteExpandStringValue(HKEY_CURRENT_USER, 'Environment', 'Path', Joined);
end;

procedure CurStepChanged(CurStep: TSetupStep);
begin
  if (CurStep = ssPostInstall) and WizardIsTaskSelected('addpath') then
    ChangePath(True);
end;

procedure CurUninstallStepChanged(CurUninstallStep: TUninstallStep);
begin
  if CurUninstallStep = usPostUninstall then
    ChangePath(False);
end;
