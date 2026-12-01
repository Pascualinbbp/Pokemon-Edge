#pragma once
#include <algorithm>
#include <cmath>
#include <vector>
#include <DirectXMath.h>
#include "../../physics/physicsWorld.hpp"
#include "../../../models/gameData.hpp"
#include "../../../utils/core/randomUtil.hpp"

// La máquina de iniciales del punto de partida: guarda una pokéball por cada inicial (especies con starter en la base de datos). Un entrenador (NPC) se va llevando
// iniciales al azar con el tiempo hasta que el jugador habla con el Profesor Oak: entonces se queda quieto y Oak deja elegir entre los que quedan. Si ya no queda
// ninguno, el jugador llega tarde: de la máquina salen las pokéballs de reserva (tabla starter_fallback: Pichu y Eevee). Los tiempos son ajustes (tabla game_setting).
// Lógica pura (sin dibujo ni interfaz): la escena la actualiza, el renderizador la dibuja y la interfaz de Oak la consulta.
class StarterMachine {
    public:
    static constexpr float HEIGHT = 1.7f;
    static constexpr float WALK_SPEED = 2.2f;
    static constexpr float EMERGE_SECONDS = 2.4f; // lo que tardan en salir las pokéballs de reserva
    static constexpr DirectX::XMFLOAT3 POSITION = { 5.6f, Physics::World::START_HEIGHT, 4.6f };
    static constexpr DirectX::XMFLOAT3 NPC_HOME = { 11.0f, Physics::World::START_HEIGHT, 10.0f };

    enum class Npc { AWAY, WALK_IN, WALK_OUT, GONE }; // GONE: ya no vuelve (el jugador habló con Oak o terminó la elección)

    std::vector<int> balls;        // especies cuyas pokéballs siguen en la máquina
    std::vector<int> taken;        // las que se llevó el entrenador
    DirectX::XMFLOAT3 npc = NPC_HOME;
    float npcYaw = 0.0f;
    Npc npcState = Npc::AWAY;
    bool talked = false;           // el jugador ya habló con Oak
    bool late = false;             // al hablar con Oak no quedaba ninguna
    bool refilled = false;         // ya salieron las de reserva
    float emerge = 0.0f;           // 0..1: progreso de las pokéballs de reserva saliendo
    bool open = false;             // la máquina está en juego (hay una partida sin pokémon inicial)

    // Carga las pokéballs de la base de datos y los tiempos de los ajustes.
    void setup(const GameData& data) {
        m_fallback = data.starterFallbacks;
        balls.clear();
        for (const PokemonSpecies& species : data.species) if (species.starter) balls.push_back(species.id);
        m_first = data.setting("starter.npc_first_pick_seconds", 14.0f);
        m_interval = data.setting("starter.npc_pick_interval_seconds", 9.0f);
        m_clock = m_first;
        open = !balls.empty() || !m_fallback.empty();
    }

    void update(float dt) {
        if (!open) return;
        if (refilled && emerge < 1.0f) emerge = (std::min)(1.0f, emerge + dt / EMERGE_SECONDS);
        if (npcState == Npc::GONE) return;
        if (talked) { // Oak ya habló: el entrenador se va y no vuelve
            if (npcState == Npc::WALK_IN) npcState = Npc::WALK_OUT;
            if (npcState == Npc::AWAY) { npcState = Npc::GONE; return; }
        }
        if (npcState == Npc::AWAY) {
            if (balls.empty()) return;
            m_clock -= dt;
            if (m_clock <= 0.0f) npcState = Npc::WALK_IN;
        } else if (npcState == Npc::WALK_IN) {
            if (walkTo(front(), dt) && !balls.empty()) { // llega y coge una al azar
                const size_t pick = static_cast<size_t>(RandomUtil::integer(0, static_cast<int>(balls.size()) - 1));
                taken.push_back(balls[pick]);
                balls.erase(balls.begin() + static_cast<long>(pick));
                npcState = Npc::WALK_OUT;
            } else if (balls.empty()) npcState = Npc::WALK_OUT;
        } else if (npcState == Npc::WALK_OUT) {
            if (walkTo(NPC_HOME, dt)) { npcState = Npc::AWAY; m_clock = m_interval; }
        }
    }

    // El jugador habla con Oak: el entrenador deja de llevarse iniciales. Devuelve true si llega tarde (no queda ninguno).
    bool talkToOak() {
        talked = true;
        late = balls.empty() && !refilled;
        return late;
    }

    // Tras explicar Oak que llega tarde: salen de la máquina las pokéballs de reserva.
    void refill() {
        if (refilled || !late) return;
        balls = m_fallback;
        refilled = true;
        emerge = 0.0f;
    }

    // El jugador eligió: la máquina se cierra (lo no elegido queda en ella solo como decorado hasta la próxima sesión).
    void choose(int speciesId) {
        balls.erase(std::remove(balls.begin(), balls.end(), speciesId), balls.end());
        open = false;
        npcState = Npc::GONE;
    }

    bool offers(int speciesId) const { return talked && std::find(balls.begin(), balls.end(), speciesId) != balls.end(); }
    // Cierra la máquina (la partida ya tiene pokémon inicial: se cargó una guardada).
    void close() { if (open) { open = false; balls.clear(); npcState = Npc::GONE; } }

    private:
    std::vector<int> m_fallback;
    float m_first = 14.0f, m_interval = 9.0f, m_clock = 14.0f;

    static DirectX::XMFLOAT3 front() { return { POSITION.x + 1.6f, POSITION.y, POSITION.z + 0.8f }; } // el entrenador se coloca delante de la máquina

    bool walkTo(const DirectX::XMFLOAT3& to, float dt) {
        const float dx = to.x - npc.x, dz = to.z - npc.z, d = std::sqrt(dx * dx + dz * dz);
        if (d < 0.08f) return true;
        const float step = (std::min)(d, WALK_SPEED * dt);
        npc.x += dx / d * step;
        npc.z += dz / d * step;
        npcYaw = std::atan2(dx, dz);
        return d - step < 0.08f;
    }
};
