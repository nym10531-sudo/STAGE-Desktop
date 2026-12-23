# STAGE für Windows 11 x64

## Version 0.7.0 · Build 70

1. Unter [Actions](../../actions/workflows/windows.yml) den erfolgreichen Lauf für main öffnen.
2. Unter Artifacts **STAGE-Installation** laden und die ZIP entpacken.
3. **STAGE-Installation.exe** ausführen. Die Installation erfolgt für das aktuelle Windows-Konto. Die EXE ist nicht digital signiert.
4. Mit dem freigeschalteten STAGE-Konto anmelden. Normale Lizenzen gelten für ein Gerät. Ein Wechsel vom iPad auf den PC kann eine Freigabe erfordern.

## Build

Der Workflow setzt die nummerierten Teile aus `windows-source` in aufsteigender Reihenfolge zusammen und prüft das Originalarchiv mit SHA-256. Der Quelltext und die Windows-Anleitung befinden sich darin unter StageKeyboard und StageWindows. Die älteren Desktop-Quellen außerhalb dieses Archivs bleiben erhalten und werden für Build 70 nicht kompiliert.

Die Firebase-Konfiguration kommt aus den GitHub-Actions-Secrets STAGE_FB_PROJECT_ID und STAGE_FB_API_KEY. Die Anmeldung und Lizenzprüfung erfolgen über Firebase Authentication und Firestore. Niemals einen Dienstkontoschlüssel eintragen.

Der Bericht enthält die Ergebnisse der Windows-Tests. Der separate Screenshot login.png stammt aus dem Testlauf ohne angemeldeten Benutzer.
