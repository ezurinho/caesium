' Caesium setup launcher. Runs install.cmd in a hidden console, writes the
' Start Menu shortcut and the per-user uninstall entry, then opens the app
' unless the caller passes --no-launch (used by silent and CI installs).
Option Explicit
Dim shell, fso, base, dest, launcher, rc, silent, i
Set shell = CreateObject("WScript.Shell")
Set fso = CreateObject("Scripting.FileSystemObject")

base = Left(WScript.ScriptFullName, InStrRev(WScript.ScriptFullName, "\"))
silent = False
For i = 0 To WScript.Arguments.Count - 1
    If LCase(WScript.Arguments(i)) = "--no-launch" Then silent = True
Next

dest = shell.ExpandEnvironmentStrings("%CAESIUM_INSTALL_DIR%")
If dest = "%CAESIUM_INSTALL_DIR%" Then
    dest = shell.ExpandEnvironmentStrings("%LOCALAPPDATA%") & "\Caesium"
End If

launcher = "cmd.exe /c """ & base & "install.cmd"""
rc = shell.Run(launcher, 0, True)
If rc <> 0 Then
    ' 0x10 shows the error in a box even under wscript.
    MsgBox "Caesium setup could not copy its files (code " & rc & ").", 16, "Caesium setup"
    WScript.Quit rc
End If

' Per-user Start Menu shortcut under the real (or overridden) APPDATA.
Dim programs, link, exePath
programs = shell.ExpandEnvironmentStrings("%APPDATA%") & "\Microsoft\Windows\Start Menu\Programs"
exePath = dest & "\caesium.exe"
If fso.FolderExists(shell.ExpandEnvironmentStrings("%APPDATA%")) And fso.FileExists(exePath) Then
    If Not fso.FolderExists(programs) Then
        ' CreateFolder only makes one level; cmd's mkdir makes the whole chain.
        shell.Run "cmd.exe /c mkdir """ & programs & """", 0, True
    End If
    If fso.FolderExists(programs) Then
        Set link = shell.CreateShortcut(programs & "\Caesium.lnk")
        link.TargetPath = exePath
        link.WorkingDirectory = dest
        link.IconLocation = exePath & ",0"
        link.Description = "Caesium workspace"
        link.Save
    End If
End If

' Per-user uninstall entry: Settings > Apps shows Caesium and can remove it.
Dim reg, versionFile, version
version = "0.0.0"
versionFile = dest & "\installed.txt"
If fso.FileExists(versionFile) Then
    On Error Resume Next
    version = Trim(fso.OpenTextFile(versionFile, 1).ReadLine)
    On Error GoTo 0
End If
On Error Resume Next
Set reg = GetObject("winmgmts:\\.\root\default:StdRegProv")
If Not reg Is Nothing Then
    Dim key
    key = "Software\Microsoft\Windows\CurrentVersion\Uninstall\Caesium"
    reg.CreateKey &H80000001, key
    reg.SetStringValue &H80000001, key, "DisplayName", "Caesium"
    reg.SetStringValue &H80000001, key, "DisplayVersion", version
    reg.SetStringValue &H80000001, key, "Publisher", "ezurinho"
    reg.SetStringValue &H80000001, key, "InstallLocation", dest
    reg.SetStringValue &H80000001, key, "DisplayIcon", exePath
    reg.SetStringValue &H80000001, key, "UninstallString", """" & dest & "\uninstall.cmd"""
    reg.SetDWORDValue &H80000001, key, "NoModify", 1
    reg.SetDWORDValue &H80000001, key, "NoRepair", 1
End If
On Error GoTo 0

If Not silent Then
    shell.Run """" & exePath & """", 1, False
End If
WScript.Quit 0
