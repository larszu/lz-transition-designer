; LZ Transition Designer – Windows installer (Inno Setup 6)
;   iscc /DVersion=0.7.1 /DStage=<folder> /DOut=<folder> packaging\windows\installer.iss
; Stage holds: Standalone\LZ Transition Designer.exe, VST3\LZ Transition Designer.vst3\...,
;              lz_transition.exe, ffmpeg.exe, LZ Transition Designer.py, Licenses\...
;
; Installs for the current user without administrator rights (PrivilegesRequired=lowest):
;   app            %LOCALAPPDATA%\Programs\LZ Transition Designer
;   VST3 plug-in   %LOCALAPPDATA%\Programs\Common\VST3 (the per-user VST3 folder; started
;                  "for all users" as administrator: C:\Program Files\Common Files\VST3)
;   Resolve        %APPDATA%\Blackmagic Design\DaVinci Resolve\Support\Fusion\Scripts\Utility
;   tools          %APPDATA%\LZ\TransitionDesigner (lz_transition.exe, ffmpeg.exe – the script looks there)
; Start menu and desktop shortcuts; the uninstaller removes everything it installed.

#ifndef Version
  #define Version "0.0.0"
#endif
#ifndef Stage
  #define Stage "..\..\stage"
#endif
#ifndef Out
  #define Out "..\..\dist"
#endif

[Setup]
AppId={{6B0E5F0C-7E8B-4B57-9C3B-2F1F6E7D7A11}
AppName=LZ Transition Designer
AppVersion={#Version}
AppVerName=LZ Transition Designer {#Version}
AppPublisher=Lars Zumpe Medienproduktion
AppPublisherURL=https://zumpelars.de/
AppSupportURL=https://github.com/larszu/lz-transition-designer
DefaultDirName={autopf}\LZ Transition Designer
DefaultGroupName=LZ Transition Designer
DisableProgramGroupPage=yes
PrivilegesRequired=lowest
PrivilegesRequiredOverridesAllowed=dialog
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
OutputDir={#Out}
OutputBaseFilename=LZ-Transition-Designer-Windows-Setup
; Symbol des Installers – App-Symbol der Familie (larszu/lz-icons)
SetupIconFile=..\icon\icon.ico
UninstallDisplayIcon={app}\LZ Transition Designer.exe
UninstallDisplayName=LZ Transition Designer
Compression=lzma2
SolidCompression=yes
WizardStyle=modern
CloseApplications=yes

[Languages]
Name: "de"; MessagesFile: "compiler:Languages\German.isl"
Name: "en"; MessagesFile: "compiler:Default.isl"

[Types]
Name: "full"; Description: "{cm:TypeFull}"
Name: "app"; Description: "{cm:TypeApp}"
Name: "custom"; Description: "{cm:TypeCustom}"; Flags: iscustom

[Components]
Name: "app"; Description: "LZ Transition Designer (App)"; Types: full app custom; Flags: fixed
Name: "vst3"; Description: "{cm:CompVst3}"; Types: full
Name: "resolve"; Description: "{cm:CompResolve}"; Types: full

[Tasks]
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"

[Files]
Source: "{#Stage}\Standalone\LZ Transition Designer.exe"; DestDir: "{app}"; Components: app; Flags: ignoreversion
Source: "{#Stage}\Licenses\*"; DestDir: "{app}\Licenses"; Components: app; Flags: ignoreversion recursesubdirs
Source: "{#Stage}\README.md"; DestDir: "{app}"; Components: app; Flags: ignoreversion
Source: "{#Stage}\VST3\LZ Transition Designer.vst3\*"; DestDir: "{autocf}\VST3\LZ Transition Designer.vst3"; Components: vst3; Flags: ignoreversion recursesubdirs createallsubdirs
Source: "{#Stage}\lz_transition.exe"; DestDir: "{userappdata}\LZ\TransitionDesigner"; Components: resolve; Flags: ignoreversion
Source: "{#Stage}\ffmpeg.exe"; DestDir: "{userappdata}\LZ\TransitionDesigner"; Components: resolve; Flags: ignoreversion
Source: "{#Stage}\LZ Transition Designer.py"; DestDir: "{userappdata}\Blackmagic Design\DaVinci Resolve\Support\Fusion\Scripts\Utility"; Components: resolve; Flags: ignoreversion

[Icons]
Name: "{autoprograms}\LZ Transition Designer"; Filename: "{app}\LZ Transition Designer.exe"
Name: "{autodesktop}\LZ Transition Designer"; Filename: "{app}\LZ Transition Designer.exe"; Tasks: desktopicon

[Run]
Filename: "{app}\LZ Transition Designer.exe"; Description: "{cm:LaunchProgram,LZ Transition Designer}"; Flags: nowait postinstall skipifsilent

[UninstallDelete]
Type: dirifempty; Name: "{userappdata}\LZ\TransitionDesigner"
Type: dirifempty; Name: "{userappdata}\LZ"

[CustomMessages]
de.TypeFull=App, Plugin und Resolve-Skript
de.TypeApp=Nur die App
de.TypeCustom=Auswählen
de.CompVst3=VST3-Plugin (Fairlight, Cubase, Reaper …)
de.CompResolve=Resolve-Skript mit Analyseprogramm und ffmpeg (LGPL)
en.TypeFull=App, plug-in and Resolve script
en.TypeApp=App only
en.TypeCustom=Custom
en.CompVst3=VST3 plug-in (Fairlight, Cubase, Reaper …)
en.CompResolve=Resolve script with analysis tool and ffmpeg (LGPL)
