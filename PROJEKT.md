# TinyTown erweitern

Die Spielschleife in `src/main.cpp` verbindet Eingabe, Simulation und Darstellung.
Für eine neue Funktion zuerst das zuständige Modul öffnen.

| Aufgabe | Einstieg |
|---|---|
| Startparameter ergänzen | `src/app/LaunchOptions.h` für den Standardwert und `LaunchOptions.cpp` für das Einlesen |
| Vorgefertigte Testszenen ändern | `src/debug/TestScenes.cpp` |
| Fahrzeugüberlappungen oder Hänger untersuchen | `src/debug/Diagnostics.cpp` |
| Spielbare Beispielstadt erweitern | `src/game/DemoCity.cpp` |
| Straßen oder Grundstücke ändern | `src/city/RoadNetwork.cpp` und `Lots.cpp` |
| Bauwerkzeuge und Bedienung ergänzen | `src/game/BuildTools.cpp` und `src/ui/Ui.cpp` |
| Fahrzeugtypen und Lenkung ändern | `src/game/VehicleCatalog.cpp` und `TrafficSteering.cpp` |
| Darstellung ändern | `src/render/`, `shaders/` und für die Modelle `tools/blender/` |

## Beispiel für eine neue Testszene

1. In `LaunchOptions.h` einen Schalter mit dem Standardwert `false` ergänzen.
2. In `LaunchOptions::parse` das Argument einlesen. Falls die Szene die normale Teststadt ersetzt, die Auswahl in `run` entsprechend ergänzen.
3. Die Szene wie `buildWalkTest` in `TestScenes.h` deklarieren und in `TestScenes.cpp` aufbauen.
4. In `main.cpp` beim Weltaufbau die Funktion aufrufen. Beim normalen Start ohne Argumente muss weiterhin das Hauptmenü erscheinen.

Neue C++-Quelldateien in der Liste für TinyTown in `CMakeLists.txt` eintragen.
Bei dauerhaftem Spielzustand zusätzlich `src/game/SaveGame.cpp` prüfen und einen alten Spielstand testen.

## Lokal prüfen

Für den vorhandenen Visual-Studio-Build im Projektverzeichnis gelten diese Befehle.

```powershell
cmake --build build-test --config Release --parallel 4
ctest --test-dir build-test -C Release --output-on-failure
```

Der Geometrietest läuft ohne Fenster. Für einen zusätzlichen Test mit Vulkan, Teststadt und Verkehr kann man den folgenden Befehl verwenden.

```powershell
.\build-test\Release\TinyTown.exe --testscene --noinput --mute --time 12 --steercheck 3
```
