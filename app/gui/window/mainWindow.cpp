#include "../../utils/core/crashUtil.hpp"
#include "../../utils/core/loggerUtil.hpp"
#include <chrono>
#include <cstdio>
#include "mainWindow.hpp"
#include "graphicsDevice.hpp"
#include "guiInput.hpp"
#include "inputHandler.hpp"
#include "../gameState.hpp"
#include "../style/icons/assetTexture.hpp"
#include "../style/guiStyle.hpp"
#include "../menus/titleComponent.hpp"
#include "../menus/menuComponent.hpp"
#include "../menus/slotsComponent.hpp"
#include "../menus/loadingComponent.hpp"
#include "../game/hudComponent.hpp"
#include "../menus/pauseComponent.hpp"
#include "../menus/controlsComponent.hpp"
#include "../menus/mapComponent.hpp"
#include "../game/inventoryComponent.hpp"
#include "../game/pokemonComponent.hpp"
#include "../game/pokedexComponent.hpp"
#include "../game/typeChartComponent.hpp"
#include "../game/researchComponent.hpp"
#include "../game/seedComponent.hpp"
#include "../game/shopComponent.hpp"
#include "../game/baseComponent.hpp"
#include "../game/buildComponent.hpp"
#include "../game/battleComponent.hpp"
#include "../game/playerComponent.hpp"
#include "../game/starterComponent.hpp"
#include "../menus/updateComponent.hpp"
#include "../../managers/databaseManager.hpp"
#include "../../managers/saveManager.hpp"
#include "../../managers/sessionManager.hpp"
#include "../../managers/updateManager.hpp"
#include "../../utils/core/pathsUtil.hpp"
#include "../../utils/core/resourceUtil.hpp"
#include "../../utils/core/timeUtil.hpp"
#include "../../utils/graphics/windowUtil.hpp"

#include <algorithm>
#include <cstdint>
#include <windows.h>
#include <dbt.h>
#include "imgui.h"
#include "imgui_impl_win32.h"
#include "imgui_impl_dx11.h"

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);

namespace {
    constexpr const char* kClassName = "PokemonEdgeEngine";
    constexpr const char* kWindowTitle = "Pokemon Edge // Game Engine Studio";
    constexpr int kWindowWidth = 960;
    constexpr int kWindowHeight = 540;

    constexpr UINT_PTR kDeviceTimerId = 1;
    constexpr UINT kDeviceRescanDelayMs = 1000;  // segunda búsqueda de mandos tras un cambio de dispositivos
    constexpr DWORD kMenuPollMs = 50;            // lectura del mando en los menús (solo con un mando conectado)
    constexpr float kMaxFrameSeconds = 0.1f;     // una pausa larga no debe disparar la simulación
    constexpr float kAutosaveSeconds = 30.0f;    // intervalo del autoguardado (solo cuenta mientras se juega)
    constexpr float kFirstAutosaveSeconds = 10.0f; // primer autoguardado tras entrar a la partida
    constexpr float kSavedNoticeSeconds = 2.5f;  // cuánto se muestra el aviso de guardado en el HUD
    constexpr float kSavedNoticeFadeIn = 0.25f;  // aparición del aviso
    constexpr float kSavedNoticeFadeOut = 0.5f;  // desvanecido final del aviso

    HWND g_hwnd = nullptr;
    Texture g_logo;
    WindowUtil::Fullscreen g_fullscreen;
    GameState g_state = GameState::TITLE_SCREEN; // a nivel de módulo para poder pausar desde WM_KILLFOCUS
    float g_loadTimer = 0.0f;   // segundos desde que empezó la carga
    int g_selectedSlot = -1;    // ranura pendiente de confirmar en la pantalla de reemplazo
    bool g_resizing = false;    // el usuario está arrastrando el borde de la ventana
    bool g_focused = false;
    float g_autosaveTimer = 0.0f;  // segundos de juego desde el último guardado
    float g_savedNotice = 0.0f;    // segundos restantes del aviso de guardado en el HUD
    GameState g_backState = GameState::PLAYING; // a dónde vuelven la mochila y los pokémon al cerrarse (juego o menú de pausa)

    // Opacidad del aviso de guardado: aparece y se desvanece suavemente.
    float savingAlpha() {
        if (g_savedNotice <= 0.0f) return 0.0f;
        const float fadeIn = (kSavedNoticeSeconds - g_savedNotice) / kSavedNoticeFadeIn;
        const float fadeOut = g_savedNotice / kSavedNoticeFadeOut;
        return (std::clamp)((std::min)(fadeIn, fadeOut), 0.0f, 1.0f);
    }

    // Redimensiona el swap chain solo si el tamaño del área cliente cambió de verdad.
    void applyResize(HWND hwnd) {
        const WindowUtil::Size size = WindowUtil::clientSize(hwnd);
        if (size.width != GraphicsDevice::width() || size.height != GraphicsDevice::height()) {
            GraphicsDevice::resize(static_cast<UINT>(size.width), static_cast<UINT>(size.height));
        }
        InputHandler::relockCursor(hwnd);
    }

    // Arranca la pantalla de carga de la partida que acaba de prepararse.
    void beginLoading() {
        g_loadTimer = 0.0f;
        g_autosaveTimer = kAutosaveSeconds - kFirstAutosaveSeconds;
        g_savedNotice = 0.0f;
        g_state = GameState::LOADING;
    }

    void startNewGame(int slot) {
        SessionManager::beginNew(slot);
        beginLoading();
    }

    void startSavedGame(int slot) {
        SessionManager::beginSaved(slot);
        beginLoading();
    }

    LRESULT CALLBACK WindowProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
        if (ImGui_ImplWin32_WndProcHandler(hwnd, msg, wParam, lParam)) return true;

        switch (msg) {
            case WM_ENTERSIZEMOVE:
                g_resizing = true;
                return 0;
            case WM_EXITSIZEMOVE: // el swap chain se redimensiona una sola vez, al soltar el borde
                g_resizing = false;
                applyResize(hwnd);
                return 0;
            case WM_SIZE: // maximizar/restaurar/pantalla completa llegan fuera del arrastre
                if (wParam != SIZE_MINIMIZED && !g_resizing) applyResize(hwnd);
                return 0;
            case WM_MOVE:
                InputHandler::relockCursor(hwnd);
                return 0;
            case WM_DEVICECHANGE: // conexión o desconexión de mandos (aviso del sistema, sin sondeo)
                if (wParam == DBT_DEVNODES_CHANGED) {
                    InputHandler::onDeviceChange();
                    SetTimer(hwnd, kDeviceTimerId, kDeviceRescanDelayMs, nullptr); // el driver puede tardar en estar listo
                }
                return TRUE;
            case WM_TIMER:
                if (wParam == kDeviceTimerId) {
                    KillTimer(hwnd, kDeviceTimerId);
                    InputHandler::onDeviceChange();
                }
                return 0;
            case WM_MOUSEMOVE:
                InputHandler::onMouseMove(lParam);
                return 0;
            case WM_LBUTTONDOWN:
                InputHandler::onMouseButton(false, true);
                return 0;
            case WM_LBUTTONUP:
                InputHandler::onMouseButton(false, false);
                return 0;
            case WM_RBUTTONDOWN:
                InputHandler::onMouseButton(true, true);
                return 0;
            case WM_RBUTTONUP:
                InputHandler::onMouseButton(true, false);
                return 0;
            case WM_MOUSEWHEEL:
                InputHandler::onMouseWheel(GET_WHEEL_DELTA_WPARAM(wParam));
                return 0;
            case WM_INPUT:
                InputHandler::onRawInput(lParam);
                return DefWindowProc(hwnd, msg, wParam, lParam); // Raw Input exige llamar a DefWindowProc
            case WM_KEYDOWN:
                InputHandler::onKey(wParam, lParam, true);
                return 0;
            case WM_KEYUP:
                InputHandler::onKey(wParam, lParam, false);
                return 0;
            case WM_SETFOCUS:
                g_focused = true;
                return 0;
            case WM_KILLFOCUS:
                g_focused = false;
                InputHandler::resetKeys();
                if (g_state == GameState::PLAYING) g_state = GameState::PAUSED;
                return 0;
            case WM_DESTROY:
                PostQuitMessage(0);
                return 0;
        }
        return DefWindowProc(hwnd, msg, wParam, lParam);
    }
}

void MainWindow::init() {
    g_hwnd = WindowUtil::create(kClassName, kWindowTitle, WindowProc, kWindowWidth, kWindowHeight);
    WindowUtil::setIcon(g_hwnd, ResourceUtil::loadIcon(IDI_ICON1));

    GraphicsDevice::init(g_hwnd);
    AssetTexture::load("sprites/ui/logo.png", g_logo); // el logo es opcional: si falla solo se registra
    InputHandler::init(g_hwnd);

    ShowWindow(g_hwnd, SW_SHOWDEFAULT);
    UpdateWindow(g_hwnd);

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;                                   // sin imgui.ini en disco
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableGamepad;        // el mando navega los menús
    GuiStyle::applyTheme();
    ImGui_ImplWin32_Init(g_hwnd);
    ImGui_ImplDX11_Init(GraphicsDevice::device(), GraphicsDevice::context());

    SessionManager::engine().init(GraphicsDevice::device());
    SessionManager::engine().setData(DatabaseManager::loadGameData());
}

void MainWindow::cleanup() {
    InputHandler::setMouseCapture(g_hwnd, false); // devuelve el cursor al sistema
    SessionManager::engine().cleanup();
    g_logo.srv.Reset();

    // ImGui debe cerrarse ANTES de liberar el dispositivo D3D.
    if (ImGui::GetCurrentContext()) {
        ImGui_ImplDX11_Shutdown();
        ImGui_ImplWin32_Shutdown();
        ImGui::DestroyContext();
    }
    GraphicsDevice::cleanup();
}

void MainWindow::run() {
    GameEngine& engine = SessionManager::engine();
    TimeUtil::FrameTimer timer;
    int redrawFrames = 2; // frames pendientes de dibujar cuando no hay animación continua
    bool wasPlaying = false;
    if (UpdateManager::active()) g_state = GameState::UPDATING; // con una actualización pendiente, es lo único que se muestra
    InputDevice shownDevice = InputHandler::activeDevice();

    const ImTextureID logoId = (ImTextureID)(intptr_t)g_logo.srv.Get();

    for (bool done = false; !done;) {
        MSG msg;
        while (PeekMessage(&msg, nullptr, 0U, 0U, PM_REMOVE)) {
            if (msg.message == WM_QUIT) done = true;
            TranslateMessage(&msg);
            DispatchMessage(&msg);
            if (msg.message != WM_INPUT) redrawFrames = 2; // los informes del mando no obligan a redibujar
        }
        if (done) break;
        CrashUtil::heartbeat();

        InputHandler::refreshDevices();

        // Al entrar/salir del juego cambia quién lee el mando: el juego (InputHandler) o la interfaz (GuiInput).
        const bool playing = g_state == GameState::PLAYING;
        if (playing != wasPlaying) {
            if (playing) GuiInput::release();
            else GuiInput::suppress();
            wasPlaying = playing;
        }
        InputHandler::setMouseCapture(g_hwnd, playing);

        // En los menús el mando también maneja la interfaz: solo se redibuja si algo cambió.
        if (!playing && g_focused && InputHandler::hasGamepad() && GuiInput::pollChanged()) redrawFrames = 2;

        // El dispositivo activo cambió (mando conectado o desconectado, o cambio de uso): redibujar las ayudas.
        if (const InputDevice device = InputHandler::activeDevice(); device != shownDevice) {
            shownDevice = device;
            redrawFrames = 2;
        }

        if (redrawFrames == 0 && !isAnimated(g_state)) {
            // Espera pasiva. Sin mando (o sin foco) no se despierta nunca por iniciativa propia.
            // Con un mando conectado se despierta cada kMenuPollMs para leerlo: Windows no avisa de
            // las pulsaciones de los mandos Xbox (XInput).
            CrashUtil::idle();
            WindowUtil::waitForMessages((g_focused && InputHandler::hasGamepad()) ? kMenuPollMs : INFINITE);
            timer.reset(); // el tiempo dormido no cuenta como dt
            continue;
        }

        const float dt = timer.tick(kMaxFrameSeconds);
        using HitchClock = std::chrono::steady_clock;
        const auto hitchStart = HitchClock::now();
        double saveMs = 0.0;

        bool justPaused = false;
        if (g_state == GameState::PLAYING) {
            const InputState input = InputHandler::poll(dt);
            if (input.pause || engine.update(dt, input) || input.inventory || input.map || input.pokedex) {
                g_state = input.pause ? GameState::PAUSED : input.inventory ? GameState::PLAYER : input.map ? GameState::MAP : input.pokedex ? GameState::POKEDEX : GameState::PAUSED;
                g_backState = GameState::PLAYING;
                redrawFrames = 2;
                justPaused = true;
            } else if (engine.takeStarterSave()) {
                SessionManager::saveCurrent(); // se acaba de elegir el inicial en la máquina
            } else if (engine.takeStarterRequest()) {
                g_state = GameState::STARTER; // el Profesor Oak ofrece los iniciales
                StarterComponent::detail::reset();
                redrawFrames = 2;
                justPaused = true;
            } else if (engine.takeSeedRequest()) {
                g_state = GameState::SEEDS;
                g_backState = GameState::PLAYING;
                redrawFrames = 2;
                justPaused = true;
            } else if (engine.takeBaseRequest()) {
                g_state = GameState::BASE;
                g_backState = GameState::PLAYING;
                redrawFrames = 2;
                justPaused = true;
            } else if (engine.takeBattleRequest()) {
                g_state = GameState::BATTLE;
                g_backState = GameState::PLAYING;
                BattleComponent::begin();
                redrawFrames = 2;
                justPaused = true;
            } else if (engine.takeShopRequest()) {
                g_state = GameState::SHOP;
                g_backState = GameState::PLAYING;
                ShopComponent::reset();
                redrawFrames = 2;
                justPaused = true;
            } else if (engine.takeResearchRequest()) {
                g_state = GameState::RESEARCH;
                g_backState = GameState::PLAYING;
                redrawFrames = 2;
                justPaused = true;
            } else {
                g_savedNotice = (std::max)(0.0f, g_savedNotice - dt);
                g_autosaveTimer += dt;
                if (g_autosaveTimer >= kAutosaveSeconds) {
                    g_autosaveTimer = 0.0f;
                    const auto saveStart = HitchClock::now();
                    if (SessionManager::saveCurrent()) g_savedNotice = kSavedNoticeSeconds;
                    saveMs = std::chrono::duration<double, std::milli>(HitchClock::now() - saveStart).count();
                }
            }
        } else if (g_state == GameState::LOADING) {
            g_loadTimer += dt;
        }

        const auto hitchUpdated = HitchClock::now();
        // GUI: fondo de la GUI. Juego: fondo propio del motor.
        const bool inGame = isInGame(g_state);
        CrashUtil::stage("fotograma: empezar");
        GraphicsDevice::beginFrame(inGame ? GameEngine::CLEAR_COLOR : GuiStyle::BACKGROUND);
        if (inGame) engine.render(GraphicsDevice::context(), GraphicsDevice::width(), GraphicsDevice::height());
        const auto hitchRendered = HitchClock::now();

        CrashUtil::stage("fotograma: interfaz");
        ImGui_ImplDX11_NewFrame();
        ImGui_ImplWin32_NewFrame();
        if (g_state != GameState::PLAYING) GuiInput::feed();
        ImGui::NewFrame();
        // El ESC que acaba de pausar el juego no debe llegar también al menú de pausa (la cerraría al instante).
        if (justPaused) ImGui::GetIO().ClearInputKeys();

        const GameState prevState = g_state;

        ImGui::SetNextWindowPos(ImVec2(0, 0));
        ImGui::SetNextWindowSize(ImGui::GetIO().DisplaySize);
        ImGui::Begin("MainCanvas", nullptr,
            ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoBringToFrontOnFocus);
        {
            static const char* const STAGES[] = { "interfaz: TITLE_SCREEN", "interfaz: MAIN_MENU", "interfaz: LOAD_MENU", "interfaz: REPLACE_MENU", "interfaz: LOADING", "interfaz: PLAYING", "interfaz: PAUSED", "interfaz: CONTROLS",
                "interfaz: MAP", "interfaz: INVENTORY", "interfaz: POKEDEX", "interfaz: TYPES", "interfaz: POKEMON", "interfaz: STARTER", "interfaz: PLAYER", "interfaz: RESEARCH", "interfaz: BATTLE",
                "interfaz: SHOP", "interfaz: SEEDS", "interfaz: PC", "interfaz: BASE", "interfaz: BUILD", "interfaz: UPDATING" };
            CrashUtil::stage(STAGES[static_cast<int>(g_state)]); // la etapa dice en qué pantalla estaba el juego al cerrarse
        }
        switch (g_state) {
            case GameState::TITLE_SCREEN:
                TitleComponent::render(g_state, logoId, g_logo.width, g_logo.height);
                break;
            case GameState::MAIN_MENU:
                switch (MenuComponent::render(g_state, SaveManager::hasSaves())) {
                    case MenuComponent::Action::NEW_GAME: {
                        const int slot = SaveManager::freeSlot();
                        if (slot >= 0) startNewGame(slot);
                        else g_state = GameState::REPLACE_MENU; // todas ocupadas: hay que eliminar una
                        break;
                    }
                    case MenuComponent::Action::LOAD_GAME:
                        g_state = GameState::LOAD_MENU;
                        break;
                    case MenuComponent::Action::NONE:
                        break;
                }
                break;
            case GameState::LOAD_MENU: {
                const int slot = SlotsComponent::renderLoad(g_state);
                if (slot >= 0) startSavedGame(slot);
                break;
            }
            case GameState::REPLACE_MENU: {
                const int slot = SlotsComponent::renderReplace(g_state, g_selectedSlot);
                if (slot >= 0) {
                    SaveManager::remove(slot);
                    startNewGame(slot);
                }
                break;
            }
            case GameState::LOADING:
                if (LoadingComponent::render(g_state, g_loadTimer, SessionManager::loadReady())) SessionManager::finishLoad();
                break;
            case GameState::PLAYING:
                HudComponent::render(InputHandler::activeDevice(), engine.status(), savingAlpha());
                break;
            case GameState::PAUSED:
                PauseComponent::render(g_state);
                break;
            case GameState::MAP:
                MapComponent::render(g_state, g_backState, engine.status());
                break;
            case GameState::CONTROLS:
                ControlsComponent::render(g_state, InputHandler::activeDevice());
                break;
            case GameState::UPDATING:
                UpdateComponent::render(g_state);
                break;
            case GameState::INVENTORY:
                InventoryComponent::render(g_state, g_backState, engine.data(), engine.storage(), engine.inventory(), engine.progress(), engine.status().farm);
                break;
            case GameState::POKEDEX:
                PokedexComponent::render(g_state, g_backState, engine.data(), engine.storage(), engine.progress());
                break;
            case GameState::TYPES:
                TypeChartComponent::render(g_state, g_backState, engine.data());
                break;
            case GameState::POKEMON:
                PokemonComponent::render(g_state, g_backState, engine.data(), engine.storage(), engine.inventory(), engine.progress(), InputHandler::activeDevice());
                break;
            case GameState::PLAYER:
                PlayerComponent::render(g_state, g_backState, engine.progress(), engine.inventory());
                break;
            case GameState::RESEARCH:
                ResearchComponent::render(g_state, g_backState, engine.data(), engine.storage(), engine.inventory());
                break;
            case GameState::SEEDS:
                SeedComponent::render(g_state, g_backState, engine);
                break;
            case GameState::BASE:
                BaseComponent::render(g_state, g_backState, engine);
                break;
            case GameState::BUILD:
                BuildComponent::render(g_state, GameState::PLAYING, engine);
                break;
            case GameState::BATTLE:
                BattleComponent::render(g_state, g_backState, engine);
                break;
            case GameState::SHOP:
                ShopComponent::render(g_state, g_backState, engine);
                break;
            case GameState::PC:
                PokemonComponent::render(g_state, g_backState, engine.data(), engine.storage(), engine.inventory(), engine.progress(), InputHandler::activeDevice(), true);
                break;
            case GameState::STARTER:
                if (StarterComponent::render(engine)) g_state = GameState::PLAYING; // Oak solo habla: el inicial se elige después, en la máquina
                break;
        }
        ImGui::End();
        GuiInput::endFrame();

        ImGui::Render();
        ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
        CrashUtil::stage("fotograma: presentar");
        const auto hitchGui = HitchClock::now();
        GraphicsDevice::present();
        {   // un fotograma que tarda más de 70 ms deja en el registro en qué fase se fue el tiempo (para cazar los tirones)
            const auto hitchEnd = HitchClock::now();
            const auto ms = [](HitchClock::time_point a, HitchClock::time_point b) { return std::chrono::duration<double, std::milli>(b - a).count(); };
            if (ms(hitchStart, hitchEnd) > 70.0) {
                char text[256];
                std::snprintf(text, sizeof(text), "fotograma %.0f ms | logica=%.1f (autoguardado %.1f) dibujo3d=%.1f interfaz=%.1f presentar=%.1f | estado=%s",
                    ms(hitchStart, hitchEnd), ms(hitchStart, hitchUpdated), saveMs, ms(hitchUpdated, hitchRendered), ms(hitchRendered, hitchGui), ms(hitchGui, hitchEnd), gameStateName(g_state));
                Logger::logInfo("HITCH", text);
            }
        }

        if (g_state != prevState) {
            Logger::logInfo("STATE", std::string(gameStateName(prevState)) + " -> " + gameStateName(g_state));
            CrashUtil::note("pantalla %.0f -> %.0f", static_cast<double>(prevState), static_cast<double>(g_state));
            redrawFrames = 2;
            if (prevState == GameState::PAUSED && (g_state == GameState::INVENTORY || g_state == GameState::POKEMON || g_state == GameState::POKEDEX || g_state == GameState::TYPES || g_state == GameState::MAP || g_state == GameState::PLAYER)) g_backState = GameState::PAUSED;
            g_fullscreen.set(g_hwnd, isFullscreen(g_state));
            if (isInGame(prevState) && !isInGame(g_state)) { SessionManager::saveCurrent(); engine.silence(); } // salir al menú guarda la partida y apaga la radio
        } else if (redrawFrames > 0) {
            --redrawFrames;
        }
    }
    if (isInGame(g_state)) SessionManager::saveCurrent(); // cerrar el juego en plena partida también guarda
    cleanup();
}
