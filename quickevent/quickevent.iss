#define APP_NAME "QuickEvent"
#define APP_NAME_LOWER "quickevent"
#define REGULATIONS_DIR "{userappdata}\quickbox\quickevent\regulations"
#ifndef SUFFIX
#define SUFFIX ""
#endif
#define SSL_DIR "C:\Qt6\Tools\OpenSSL\Win_x64\bin"

[Setup]
AppName={#APP_NAME}
AppVerName={#APP_NAME} {#VERSION}
AppPublisher=Fanda Vacek
AppPublisherURL=http://www.{#APP_NAME_LOWER}.cz
AppSupportURL=http://www.{#APP_NAME_LOWER}.cz
AppUpdatesURL=http://www.{#APP_NAME_LOWER}.cz
DefaultDirName=C:\{#APP_NAME}
DefaultGroupName={#APP_NAME}
OutputDir={#BUILD_DIR}\_inno\{#APP_NAME_LOWER}
DisableDirPage=no
OutputBaseFilename={#APP_NAME_LOWER}-{#VERSION}{#SUFFIX}-setup
Compression=lzma
SolidCompression=yes

[Tasks]
Name: regulations; Description: "Competition Regulations"
Name: desktopicon; Description: {cm:CreateDesktopIcon}; GroupDescription: {cm:AdditionalIcons}; Flags: unchecked
Name: quicklaunchicon; Description: {cm:CreateQuickLaunchIcon}; GroupDescription: {cm:AdditionalIcons}; Flags: unchecked

[Dirs]
Name: "{#REGULATIONS_DIR}"

[Files]
Source: {#BUILD_DIR}\bin\*; Excludes: "\regulations\*"; DestDir: {app}; Flags: ignoreversion recursesubdirs
; Seed other Windows accounts on first use, including when Setup was elevated as a different user.
Source: "{#BUILD_DIR}\bin\regulations\default.yaml"; DestDir: "{app}\regulations"; Flags: ignoreversion
Source: "{#BUILD_DIR}\bin\regulations\*"; Excludes: "\default.yaml"; DestDir: "{app}\regulations"; Tasks: regulations; Flags: ignoreversion recursesubdirs
Source: "{#BUILD_DIR}\bin\regulations\default.yaml"; DestDir: "{#REGULATIONS_DIR}"; Flags: ignoreversion overwritereadonly uninsneveruninstall
Source: "{#BUILD_DIR}\bin\regulations\*"; Excludes: "\default.yaml"; DestDir: "{#REGULATIONS_DIR}"; Tasks: regulations; Flags: ignoreversion overwritereadonly recursesubdirs uninsneveruninstall

[Icons]
Name: {group}\{#APP_NAME}; Filename: {app}\{#APP_NAME_LOWER}.exe
Name: {group}\{cm:UninstallProgram,{#APP_NAME}}; Filename: {uninstallexe}
Name: {userdesktop}\{#APP_NAME}; Filename: {app}\{#APP_NAME_LOWER}.exe; Tasks: desktopicon
Name: {userappdata}\Microsoft\Internet Explorer\Quick Launch\{#APP_NAME}; Filename: {app}\{#APP_NAME_LOWER}.exe; Tasks: quicklaunchicon

[Run]
Filename: {app}\{#APP_NAME_LOWER}.exe; Description: {cm:LaunchProgram,{#APP_NAME}}; Flags: nowait postinstall skipifsilent
