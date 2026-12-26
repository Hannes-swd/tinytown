#include "app/LaunchOptions.h"
#include "debug/Diagnostics.h"
#include "game/DemoCity.h"
#include "geometry/Skeleton.h"
#include "game/CityStats.h"
#include "game/Hitch.h"
#include "game/Traffic.h"
#include "game/Transit.h"
#include "render/VulkanContext.h"
#include "ui/Ui.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>

bool tt::app::LaunchOptions::parse(int argc, char* argv[]) {
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--startertest") == 0) {
            starterTest = true;
            continue;
        } else if (std::strcmp(argv[i], "--starterloan") == 0 && i + 1 < argc) {
            starterLoan = std::strtod(argv[++i], nullptr);
            continue;
        } else if (std::strcmp(argv[i], "--nohelp") == 0) {
            tt::CityStats::g_startHelp = false;
            continue;
        }
        if (std::strcmp(argv[i], "--skeltest") == 0) {
            // Test: gerades Skelett eines Vielecks (x y x y ...) ausgeben und beenden
            tt::Polyline poly;
            for (int k = i + 1; k + 1 < argc; k += 2) {
                poly.emplace_back(std::strtof(argv[k], nullptr), std::strtof(argv[k + 1], nullptr));
            }
            std::vector<std::vector<glm::vec3>> faces;
            const bool ok = tt::straightSkeleton(poly, faces);
            std::fprintf(stderr, "Skelett %s, %zu Flächen\n", ok ? "ok" : "fehlgeschlagen", faces.size());
            for (size_t f = 0; f < faces.size(); ++f) {
                std::fprintf(stderr, "Fläche %zu:", f);
                for (const glm::vec3& p : faces[f]) {
                    std::fprintf(stderr, " (%.2f %.2f h%.2f)", p.x, p.z, p.y);
                }
                std::fprintf(stderr, "\n");
            }
            return false;
        }
        if (std::strcmp(argv[i], "--testscene") == 0) {
            testScene = true;
        } else if (std::strcmp(argv[i], "--menu") == 0) { // Hauptmenü wie beim normalen Start (Test)
            menu = true;
        } else if (std::strcmp(argv[i], "--menupage") == 0 && i + 1 < argc) { // Test: Seite (1 Neu, 2 Laden, 3-5 Einstellungen)
            menu = true;
            menuPage = std::atoi(argv[++i]);
        } else if (std::strcmp(argv[i], "--menupause") == 0) { // Test: Pause-Menü statt Startbildschirm
            menu = true;
            menuPause = true;
        } else if (std::strcmp(argv[i], "--mute") == 0) { // ohne Ton (Tests)
            mute = true;
        } else if (std::strcmp(argv[i], "--sound") == 0) { // Ton auch bei Test-Starts
            sound = true;
        } else if (std::strcmp(argv[i], "--audiotest") == 0) { // stumm: Musik-Dekoder prüfen
            audioTest = true;
        } else if (std::strcmp(argv[i], "--noinput") == 0) {
            noInput = true;
        } else if (std::strcmp(argv[i], "--styletest") == 0) {
            styleTest = true;
        } else if (std::strcmp(argv[i], "--selectdemo") == 0) {
            selectDemo = true;
        } else if (std::strcmp(argv[i], "--selectblock") == 0) {
            selectDemo = true;
            selectBlock = true;
        } else if (std::strcmp(argv[i], "--selfloors") == 0 && i + 1 < argc) {
            selFloors = std::atoi(argv[++i]);
        } else if (std::strcmp(argv[i], "--selupgrade") == 0 && i + 1 < argc) {
            selUpgrade = std::atoi(argv[++i]);
        } else if (std::strcmp(argv[i], "--selruin") == 0) {
            selRuin = true;
        } else if (std::strcmp(argv[i], "--housepage") == 0 && i + 1 < argc) {
            housePage = std::atoi(argv[++i]);
        } else if (std::strcmp(argv[i], "--walktest") == 0) {
            walkTest = true;
        } else if (std::strcmp(argv[i], "--roadtest") == 0) {
            roadTest = true;
        } else if (std::strcmp(argv[i], "--cities") == 0) {
            cityTest = true;
        } else if (std::strcmp(argv[i], "--gardenkind") == 0 && i + 2 < argc) {
            gardenKind = std::atoi(argv[++i]);
            gardenLevel = std::atoi(argv[++i]);
        } else if (std::strcmp(argv[i], "--terrainraise") == 0 && i + 4 < argc) {
            terrainRaise.emplace_back(std::atof(argv[i + 1]), std::atof(argv[i + 2]), std::atof(argv[i + 3]), std::atof(argv[i + 4]));
            i += 4;
        } else if (std::strcmp(argv[i], "--terrainseed") == 0 && i + 1 < argc) {
            terrainSeed = static_cast<uint32_t>(std::atoi(argv[++i]));
        } else if (std::strcmp(argv[i], "--lotcurve") == 0) {
            lotPreviewCurve = true;
        } else if (std::strcmp(argv[i], "--lotsweep") == 0 && i + 2 < argc) {
            lotSweep.x = static_cast<float>(std::atof(argv[++i]));
            lotSweep.y = static_cast<float>(std::atof(argv[++i]));
        } else if (std::strcmp(argv[i], "--lotpreview") == 0) {
            while (i + 2 < argc && std::strncmp(argv[i + 1], "--", 2) != 0 && std::strncmp(argv[i + 2], "--", 2) != 0) {
                lotPreview.emplace_back(static_cast<float>(std::atof(argv[i + 1])), static_cast<float>(std::atof(argv[i + 2])));
                i += 2;
            }
        } else if (std::strcmp(argv[i], "--fill") == 0 && i + 3 < argc) {
            testFills.emplace_back(std::atof(argv[i + 1]), std::atof(argv[i + 2]), std::atof(argv[i + 3]));
            i += 3;
        } else if (std::strcmp(argv[i], "--road") == 0 && i + 1 < argc) {
            testRoads.push_back({std::atoi(argv[++i]), {}});
            while (i + 2 < argc && std::strncmp(argv[i + 1], "--", 2) != 0 && std::strncmp(argv[i + 2], "--", 2) != 0) {
                testRoads.back().second.emplace_back(static_cast<float>(std::atof(argv[i + 1])), static_cast<float>(std::atof(argv[i + 2])));
                i += 2;
            }
        } else if ((std::strcmp(argv[i], "--roadat") == 0 || std::strcmp(argv[i], "--removeat") == 0) && i + 1 < argc) {
            const bool rem = std::strcmp(argv[i], "--removeat") == 0;
            LateRoad r{static_cast<float>(std::atof(argv[++i])), 1, {}, rem, false};
            if (!rem && i + 1 < argc) {
                r.type = std::atoi(argv[++i]);
            }
            while (i + 2 < argc && std::strncmp(argv[i + 1], "--", 2) != 0 && std::strncmp(argv[i + 2], "--", 2) != 0) {
                r.pts.emplace_back(static_cast<float>(std::atof(argv[i + 1])), static_cast<float>(std::atof(argv[i + 2])));
                i += 2;
            }
            if (!r.pts.empty()) {
                lateRoads.push_back(r);
            }
        } else if (std::strcmp(argv[i], "--latelot") == 0) {
            testLotsLate.emplace_back();
            while (i + 2 < argc && std::strncmp(argv[i + 1], "--", 2) != 0 && std::strncmp(argv[i + 2], "--", 2) != 0) {
                testLotsLate.back().emplace_back(static_cast<float>(std::atof(argv[i + 1])), static_cast<float>(std::atof(argv[i + 2])));
                i += 2;
            }
        } else if (std::strcmp(argv[i], "--line") == 0 && i + 3 < argc) {
            TestLine l;
            l.bits = std::atoi(argv[++i]);
            l.at.x = std::strtof(argv[++i], nullptr);
            l.at.y = std::strtof(argv[++i], nullptr);
            testLines.push_back(l);
        } else if (std::strcmp(argv[i], "--rail") == 0 || std::strcmp(argv[i], "--trainline") == 0) {
            auto& list = std::strcmp(argv[i], "--rail") == 0 ? testRails : testTrainLines;
            list.emplace_back();
            while (i + 2 < argc && std::strncmp(argv[i + 1], "--", 2) != 0 && std::strncmp(argv[i + 2], "--", 2) != 0) {
                const float x = std::strtof(argv[++i], nullptr);
                const float z = std::strtof(argv[++i], nullptr);
                list.back().emplace_back(x, z);
            }
        } else if (std::strcmp(argv[i], "--tramtrack") == 0 && i + 2 < argc) {
            const float x = std::strtof(argv[++i], nullptr);
            const float z = std::strtof(argv[++i], nullptr);
            testTramTracks.emplace_back(x, z);
        } else if (std::strcmp(argv[i], "--busstop") == 0 && i + 2 < argc) {
            const float x = std::strtof(argv[++i], nullptr);
            const float z = std::strtof(argv[++i], nullptr);
            testBusStops.emplace_back(x, z);
        } else if (std::strcmp(argv[i], "--busline") == 0) {
            testBusLines.emplace_back();
            while (i + 2 < argc && std::strncmp(argv[i + 1], "--", 2) != 0 && std::strncmp(argv[i + 2], "--", 2) != 0) {
                testBusLines.back().emplace_back(std::strtof(argv[i + 1], nullptr), std::strtof(argv[i + 2], nullptr));
                i += 2;
            }
        } else if (std::strcmp(argv[i], "--lineall") == 0 && i + 1 < argc) {
            lineAll = std::atoi(argv[++i]);
        } else if (std::strcmp(argv[i], "--utilreport") == 0) {
            utilReport = true;
        } else if (std::strcmp(argv[i], "--statmap") == 0 && i + 1 < argc) {
            statMap = std::atoi(argv[++i]);
        } else if (std::strcmp(argv[i], "--statsreport") == 0) {
            statsReport = true;
        } else if (std::strcmp(argv[i], "--costtest") == 0) {
            costTest = true;
        } else if (std::strcmp(argv[i], "--longtest") == 0) {
            longTest = true;
            simSpeed = 8.0f;
            if (i + 1 < argc && std::strcmp(argv[i + 1], "grow") == 0) {
                longTestGrow = true;
                ++i;
            }
        } else if (std::strcmp(argv[i], "--zonetest") == 0) {
            zoneTest = true;
        } else if (std::strcmp(argv[i], "--panels") == 0) {
            panels = true; // Test: Haushalt und Statistik offen
        } else if (std::strcmp(argv[i], "--sandbox") == 0) {
            sandbox = true;
        } else if (std::strcmp(argv[i], "--moverate") == 0 && i + 1 < argc) {
            moveRate = static_cast<float>(std::strtod(argv[++i], nullptr));
        } else if (std::strcmp(argv[i], "--money") == 0 && i + 1 < argc) {
            startMoney = std::strtod(argv[++i], nullptr);
        } else if (std::strcmp(argv[i], "--utilview") == 0) {
            utilView = true;
        } else if (std::strcmp(argv[i], "--garbagerate") == 0 && i + 1 < argc) {
            garbageRate = std::strtof(argv[++i], nullptr);
        } else if (std::strcmp(argv[i], "--garbagefill") == 0 && i + 1 < argc) {
            garbageFill = std::strtof(argv[++i], nullptr);
        } else if (std::strcmp(argv[i], "--civic") == 0 && i + 4 < argc) {
            TestCivic c;
            c.type = std::atoi(argv[++i]);
            c.level = std::atoi(argv[++i]);
            c.style = std::atoi(argv[++i]);
            c.addons = std::atoi(argv[++i]);
            while (i + 2 < argc && std::strncmp(argv[i + 1], "--", 2) != 0 && std::strncmp(argv[i + 2], "--", 2) != 0) {
                c.pts.emplace_back(static_cast<float>(std::atof(argv[i + 1])), static_cast<float>(std::atof(argv[i + 2])));
                i += 2;
            }
            testCivics.push_back(c);
        } else if (std::strcmp(argv[i], "--district") == 0 && i + 1 < argc) {
            std::pair<int, std::vector<glm::vec2>> d;
            d.first = std::atoi(argv[++i]);
            while (i + 2 < argc && std::strncmp(argv[i + 1], "--", 2) != 0 && std::strncmp(argv[i + 2], "--", 2) != 0) {
                d.second.emplace_back(static_cast<float>(std::atof(argv[i + 1])), static_cast<float>(std::atof(argv[i + 2])));
                i += 2;
            }
            testDistricts.push_back(d);
        } else if (std::strcmp(argv[i], "--districtclaim") == 0 && i + 1 < argc) {
            districtClaim = std::atoi(argv[++i]);
        } else if (std::strcmp(argv[i], "--districtsel") == 0 && i + 1 < argc) {
            districtSel = std::atoi(argv[++i]);
        } else if (std::strcmp(argv[i], "--roaddrag") == 0 && i + 4 < argc) {
            glm::vec4 d;
            for (int k = 0; k < 4; ++k) {
                d[k] = static_cast<float>(std::atof(argv[++i]));
            }
            testRoadDrags.push_back(d);
        } else if (std::strcmp(argv[i], "--circle") == 0 && i + 4 < argc) {
            testCircles.emplace_back(std::strtof(argv[i + 1], nullptr), std::strtof(argv[i + 2], nullptr),
                                       std::strtof(argv[i + 3], nullptr), std::strtof(argv[i + 4], nullptr));
            i += 4;
        } else if (std::strcmp(argv[i], "--peoplelog") == 0) {
            peopleLog = true;
        } else if (std::strcmp(argv[i], "--people") == 0 && i + 1 < argc) {
            testPeople = std::atoi(argv[++i]);
        } else if (std::strcmp(argv[i], "--peoplescene") == 0 && i + 1 < argc) {
            peopleScene = std::atoi(argv[++i]);
        } else if (std::strcmp(argv[i], "--peopleshow") == 0 && i + 2 < argc) {
            peopleShow = true;
            peopleShowAt = glm::vec2(std::strtof(argv[i + 1], nullptr), std::strtof(argv[i + 2], nullptr));
            i += 2;
        } else if (std::strcmp(argv[i], "--vehicleshow") == 0) {
            vehicleShow = true;
        } else if (std::strcmp(argv[i], "--watchact") == 0 && i + 1 < argc) {
            watchAct = std::atoi(argv[++i]);
        } else if (std::strcmp(argv[i], "--showsteer") == 0 && i + 1 < argc) {
            showSteer = std::strtof(argv[++i], nullptr);
        } else if (std::strcmp(argv[i], "--showroll") == 0 && i + 1 < argc) {
            showRoll = std::strtof(argv[++i], nullptr);
        } else if (std::strcmp(argv[i], "--wheelcheck") == 0) {
            wheelCheck = true;
        } else if (std::strcmp(argv[i], "--doorshow") == 0 && i + 1 < argc) {
            vehicleShow = true;
            doorShow = std::strtof(argv[i + 1], nullptr);
            ++i;
        } else if (std::strcmp(argv[i], "--roadopt") == 0 && i + 6 < argc) {
            roadOpts.push_back({{std::strtof(argv[i + 1], nullptr), std::strtof(argv[i + 2], nullptr)}, std::atoi(argv[i + 3]), std::atoi(argv[i + 4]), std::atoi(argv[i + 5]), std::atoi(argv[i + 6])});
            i += 6;
        } else if (std::strcmp(argv[i], "--opendrop") == 0 && i + 1 < argc) { // Test: Auswahlliste offen (1 Spuren, 2 Tempo)
            tt::Ui::debugOpenDrop(std::atoi(argv[++i]));
        } else if (std::strcmp(argv[i], "--lanes") == 0 && i + 3 < argc) {
            testLanes.emplace_back(std::strtof(argv[i + 1], nullptr), std::strtof(argv[i + 2], nullptr), std::strtof(argv[i + 3], nullptr));
            i += 3;
        } else if (std::strcmp(argv[i], "--oneway") == 0 && i + 3 < argc) {
            testOneWays.emplace_back(std::strtof(argv[i + 1], nullptr), std::strtof(argv[i + 2], nullptr), std::strtof(argv[i + 3], nullptr));
            i += 3;
        } else if (std::strcmp(argv[i], "--junction") == 0 && i + 4 < argc) {
            testJunctions.push_back({glm::vec2(std::strtof(argv[i + 1], nullptr), std::strtof(argv[i + 2], nullptr)), std::atoi(argv[i + 3]), std::atoi(argv[i + 4])});
            i += 4;
        } else if (std::strcmp(argv[i], "--jforbid") == 0 && i + 5 < argc) {
            testForbids.push_back({glm::vec2(std::strtof(argv[i + 1], nullptr), std::strtof(argv[i + 2], nullptr)), glm::vec2(std::strtof(argv[i + 3], nullptr), std::strtof(argv[i + 4], nullptr)), argv[i + 5][0]});
            i += 5;
        } else if (std::strcmp(argv[i], "--jselect") == 0 && i + 3 < argc) {
            jSelect = glm::vec3(std::strtof(argv[i + 1], nullptr), std::strtof(argv[i + 2], nullptr), std::strtof(argv[i + 3], nullptr));
            hasJSelect = true;
            i += 3;
        } else if (std::strcmp(argv[i], "--transitsavetest") == 0 && i + 1 < argc) {
            transitSaveTest = argv[++i];
        } else if (std::strcmp(argv[i], "--democity") == 0) {
            demoCity = true;
            terrainSeed = tt::findFlatSeed(1, 150);
        } else if (std::strcmp(argv[i], "--saveafter") == 0 && i + 1 < argc) {
            saveAfter = static_cast<float>(std::atof(argv[++i]));
        } else if (std::strcmp(argv[i], "--saveas") == 0 && i + 1 < argc) {
            saveAs = argv[++i];
        } else if (std::strcmp(argv[i], "--dumproads") == 0) {
            dumpRoads = true;
        } else if (std::strcmp(argv[i], "--saves") == 0) {
            openSaves = true;
        } else if (std::strcmp(argv[i], "--autosavetest") == 0) {
            autoSaveTest = true;
        } else if (std::strcmp(argv[i], "--loadsave") == 0 && i + 1 < argc) {
            loadSave = argv[++i];
        } else if (std::strcmp(argv[i], "--jdebug") == 0 && i + 3 < argc) {
            jDebug = glm::ivec3(std::atoi(argv[i + 1]), std::atoi(argv[i + 2]), std::atoi(argv[i + 3]));
            hasJDebug = true;
            i += 3;
        } else if (std::strcmp(argv[i], "--roadsel") == 0 && i + 2 < argc) {
            roadSel = glm::vec2(std::strtof(argv[i + 1], nullptr), std::strtof(argv[i + 2], nullptr));
            hasRoadSel = true;
            i += 2;
        } else if (std::strcmp(argv[i], "--emergency") == 0 && i + 3 < argc) {
            testEmergencies.push_back({std::atoi(argv[i + 1]), glm::vec2(std::strtof(argv[i + 2], nullptr), std::strtof(argv[i + 3], nullptr))});
            i += 3;
        } else if (std::strcmp(argv[i], "--novsync") == 0) {
            tt::g_presentImmediate = true; // Bildrate messen ohne Bildschirm-Takt
        } else if (std::strcmp(argv[i], "--drivetest") == 0 && i + 1 < argc) {
            driveTest = std::strtof(argv[++i], nullptr);
        } else if (std::strcmp(argv[i], "--drivemodel") == 0 && i + 1 < argc) {
            driveModel = std::atoi(argv[++i]);
        } else if (std::strcmp(argv[i], "--fpview") == 0 && i + 4 < argc) {
            for (int k = 0; k < 4; ++k) {
                fpViewArgs[k] = std::strtof(argv[i + 1 + k], nullptr);
            }
            fpView = true;
            i += 4;
        } else if (std::strcmp(argv[i], "--weather") == 0 && i + 1 < argc) {
            weather = std::clamp(std::atoi(argv[++i]), -1, 3);
        } else if (std::strcmp(argv[i], "--nofar") == 0) {
            noFar = true;
        } else if (std::strcmp(argv[i], "--hitchlog") == 0) { // langsame Bilder mit den teuersten Abschnitten melden
            tt::hitch::g_on = true;
        } else if (std::strcmp(argv[i], "--fpslog") == 0) {
            fpsLog = true;
        } else if (std::strcmp(argv[i], "--overlapcheck") == 0) {
            overlapCheck = true;
            tt::debug::startWatchdog();
        } else if (std::strcmp(argv[i], "--steercheck") == 0) { // [Sekunden im Schnelllauf]
            steerCheck = i + 1 < argc && argv[i + 1][0] != '-' ? std::atoi(argv[++i]) : 0;
        } else if (std::strcmp(argv[i], "--steerwatch") == 0 && i + 1 < argc) {
            steerWatch = std::atoi(argv[++i]);
        } else if (std::strcmp(argv[i], "--steerlog") == 0) {
            steerVerbose = true;
            tt::g_steerLog = true;
        } else if (std::strcmp(argv[i], "--ridewatch") == 0 && i + 1 < argc) {
            rideWatch = std::atoi(argv[++i]);
            tt::Transit::testDemand = 60.0f;
        } else if (std::strcmp(argv[i], "--simspeed") == 0 && i + 1 < argc) {
            simSpeed = std::clamp(std::strtof(argv[++i], nullptr), 0.1f, 8.0f);
        } else if (std::strcmp(argv[i], "--eventrate") == 0 && i + 1 < argc) {
            eventRate = std::strtof(argv[++i], nullptr);
        } else if (std::strcmp(argv[i], "--traffic") == 0 && i + 1 < argc) {
            testTraffic = std::atoi(argv[++i]);
        } else if (std::strcmp(argv[i], "--lotstyle") == 0 && i + 1 < argc) {
            testLotStyle = std::atoi(argv[++i]);
        } else if (std::strcmp(argv[i], "--curvelot") == 0) {
            testCurveLots.emplace_back();
            while (i + 2 < argc && std::strncmp(argv[i + 1], "--", 2) != 0 && std::strncmp(argv[i + 2], "--", 2) != 0) {
                testCurveLots.back().emplace_back(static_cast<float>(std::atof(argv[i + 1])), static_cast<float>(std::atof(argv[i + 2])));
                i += 2;
            }
        } else if (std::strcmp(argv[i], "--lot") == 0) {
            testLots.emplace_back();
            while (i + 2 < argc && std::strncmp(argv[i + 1], "--", 2) != 0 && std::strncmp(argv[i + 2], "--", 2) != 0) {
                testLots.back().emplace_back(static_cast<float>(std::atof(argv[i + 1])), static_cast<float>(std::atof(argv[i + 2])));
                i += 2;
            }
        } else if (std::strcmp(argv[i], "--river") == 0 && i + 1 < argc) {
            testRivers.push_back({static_cast<float>(std::atof(argv[++i])), {}});
            while (i + 2 < argc && std::strncmp(argv[i + 1], "--", 2) != 0 && std::strncmp(argv[i + 2], "--", 2) != 0) {
                testRivers.back().second.emplace_back(static_cast<float>(std::atof(argv[i + 1])), static_cast<float>(std::atof(argv[i + 2])));
                i += 2;
            }
        } else if (std::strcmp(argv[i], "--shape") == 0 && i + 5 < argc) {
            TestShape s;
            s.cut = std::atoi(argv[i + 1]) != 0;
            s.a = glm::vec2(std::strtof(argv[i + 2], nullptr), std::strtof(argv[i + 3], nullptr));
            s.b = glm::vec2(std::strtof(argv[i + 4], nullptr), std::strtof(argv[i + 5], nullptr));
            testShapes.push_back(s);
            i += 5;
        } else if ((std::strcmp(argv[i], "--block") == 0 || std::strcmp(argv[i], "--blockedit") == 0) && i + 10 < argc) {
            TestShape s;
            s.kind = std::strcmp(argv[i], "--block") == 0 ? 1 : 2;
            for (int k = 0; k < 4; ++k) {
                s.q[static_cast<size_t>(k)] = glm::vec2(std::strtof(argv[i + 1 + 2 * k], nullptr),
                                                        std::strtof(argv[i + 2 + 2 * k], nullptr));
            }
            s.floors = std::atoi(argv[i + 9]);
            if (s.kind == 1) {
                s.cut = std::atoi(argv[i + 10]) != 0;
            } else {
                s.sel = std::atoi(argv[i + 10]);
                s.hover = i + 11 < argc ? std::atoi(argv[i + 11]) : -1;
                ++i;
            }
            testShapes.push_back(s);
            i += 10;
        } else if (std::strcmp(argv[i], "--blockspawn") == 0) {
            blockSpawn = true;
        } else if (std::strcmp(argv[i], "--facadetest") == 0) {
            facadeTest = true;
        } else if (std::strcmp(argv[i], "--deco") == 0 && i + 6 < argc) {
            decoTests.push_back(TestDeco{std::atoi(argv[i + 1]), std::atoi(argv[i + 2]), std::strtof(argv[i + 3], nullptr),
                                           std::strtof(argv[i + 4], nullptr), std::strtof(argv[i + 5], nullptr),
                                           std::atoi(argv[i + 6]) != 0});
            i += 6;
        } else if (std::strcmp(argv[i], "--roof") == 0 && i + 5 < argc) {
            tt::RoofSettings r;
            r.kind = std::atoi(argv[i + 1]);
            r.pitchDeg = std::strtof(argv[i + 2], nullptr);
            r.overhang = std::strtof(argv[i + 3], nullptr);
            r.ridge = std::atoi(argv[i + 4]);
            r.material = static_cast<tt::RoofMaterial>(std::clamp(std::atoi(argv[i + 5]), 0, 6));
            roofTest = r;
            i += 5;
        } else if (std::strcmp(argv[i], "--roofitem") == 0 && i + 4 < argc) {
            roofItems.push_back(TestRoofItem{std::atoi(argv[i + 1]),
                                               glm::vec2(std::strtof(argv[i + 2], nullptr), std::strtof(argv[i + 3], nullptr)),
                                               std::atoi(argv[i + 4]) != 0});
            i += 4;
        } else if (std::strcmp(argv[i], "--uitab") == 0 && i + 1 < argc) {
            uiTab = std::atoi(argv[i + 1]);
            i += 1;
        } else if (std::strcmp(argv[i], "--buildfreeze") == 0 && i + 1 < argc) {
            buildFreeze = std::strtof(argv[i + 1], nullptr);
            i += 1;
        } else if (std::strcmp(argv[i], "--roofsel") == 0 && i + 1 < argc) {
            roofSel = std::atoi(argv[i + 1]);
            i += 1;
        } else if (std::strcmp(argv[i], "--windowsel") == 0 && i + 2 < argc) {
            windowSel = glm::ivec2(std::atoi(argv[i + 1]), std::atoi(argv[i + 2]));
            i += 2;
        } else if (std::strcmp(argv[i], "--windowadd") == 0 && i + 4 < argc) {
            windowAdd = TestWindowAdd{std::atoi(argv[i + 1]), std::atoi(argv[i + 2]), std::strtof(argv[i + 3], nullptr),
                                        std::strtof(argv[i + 4], nullptr)};
            i += 4;
        } else if (std::strcmp(argv[i], "--wing") == 0 && i + 3 < argc) {
            TestWing w;
            w.p = glm::vec2(std::strtof(argv[i + 1], nullptr), std::strtof(argv[i + 2], nullptr));
            w.delta = std::atoi(argv[i + 3]);
            testWings.push_back(w);
            i += 3;
        } else if (std::strcmp(argv[i], "--gardenpanel") == 0 && i + 1 < argc) {
            gardenPanel = std::atoi(argv[++i]);
        } else if (std::strcmp(argv[i], "--civicbump") == 0) {
            civicBump = true;
        } else if (std::strcmp(argv[i], "--gardentest") == 0) {
            gardenTest = true;
        } else if (std::strcmp(argv[i], "--upgradetest") == 0) {
            upgradeTest = true;
        } else if (std::strcmp(argv[i], "--view") == 0 && i + 5 < argc) {
            // --view x z drehungGrad neigungGrad entfernung (für Screenshots)
            for (int k = 0; k < 5; ++k) {
                view[k] = std::strtof(argv[i + 1 + k], nullptr);
            }
            hasView = true;
            i += 5;
        } else if (std::strcmp(argv[i], "--time") == 0 && i + 1 < argc) {
            startHour = std::strtof(argv[++i], nullptr);
            fixedTime = true;
        }
    }

    if (argc == 1) {
        menu = true; // normaler Start: Hauptmenü mit Kamerafahrt über die Teststadt
    }
    if (menu) {
        testScene = true;
    }
    return true;
}
