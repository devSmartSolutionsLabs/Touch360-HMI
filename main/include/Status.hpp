#ifndef STATUS_INC
#define STATUS_INC

/**
 * Estado de máquina (único). El motivo de parada va aparte.
 */
enum class MachineState {
	IDLE = 0,     // lista, vueltas = 0
	RUNNING,      // produciendo
	PAUSED,       // pausa del operario (conserva vueltas)
	STOPPED,      // parada por Stop o por corte de papel
	COMPLETED,    // ciclo terminado
	TEST          // mantenimiento (solo desde IDLE)
};

/**
 * Motivo de la parada en STOPPED.
 */
enum class StopReason {
	NONE = 0,
	OPERATOR,
	PAPER_UP,
	PAPER_DOWN,
	OTHER
};

/**
 * Fase interna dentro de RUNNING.
 */
enum class RunPhase {
	ACCELERATING = 0,
	STEADY,
	DECELERATING
};

#define TEXT_STATUS_IDLE "off"
#define TEXT_STATUS_RUNNING "running"
#define TEXT_STATUS_PAUSED "paused"
#define TEXT_STATUS_STOPPED "stopped"
#define TEXT_STATUS_COMPLETED "finished"
#define TEXT_STATUS_TEST "testing"

#endif
