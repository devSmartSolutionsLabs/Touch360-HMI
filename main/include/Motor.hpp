#ifndef MOTOR_INC
#define MOTOR_INC

#include "Thread.hpp"
#include "Commodity.hpp"

#define PIN_PAPER_UP 4
#define PIN_PAPER_DOWN 5
#define PIN_SPIN 6
#define PIN_TEST 7

#define PIN_MOTOR 0
#define PIN_ELECTROVALVE 2

#define MAX_MOTOR_VELOCITY 1200

#include "Status.hpp"

void IRAM_ATTR interruptMotorSecondHand(void* arg);

/**
 * The single motor for controlling it.
 */
class Motor : public Thread {
	protected:
		static Motor * motor;
		Motor();
		Motor(const char * name);

		volatile Commodity paperUpStatus;
		volatile Commodity paperDownStatus;

		volatile int maxAngularVelocity;
		volatile int angularVelocity;
		volatile unsigned int maxSpinsQuantity;
		volatile unsigned int currentSpinsQuantity;
		volatile MachineState state;
		volatile StopReason stopReason;
		volatile RunPhase phase;
		volatile unsigned int spinsAtStop;

		void enterRunning(bool resetSpins);
		void goStopped(StopReason reason);

		/* Lazo cerrado de velocidad (rev/s). */
		float refSpeed;
		float measSpeed;
		float piIntegral;
		float vPeak;
		float kp;
		float ki;
		float kd;
		float vMin;
		float vMaxScale;
		float accel;
		float derivFiltered;
		float lastMeas;
		float lastOutput;
		bool pulseSeen;
		int64_t lastPulseUs;
		int64_t lastProfileUs;
		int64_t startUs;
		int controlCounter;

		void loadControlGains();
		void updateSpeedLoop(float dt);

	public:
		esp_timer_handle_t secondHandTimer = nullptr;

		// For singleton
		static Motor * getInstance();
		Motor(Motor &other) = delete;
		void operator=(const Motor &) = delete;

		void run(void* data);

		void parseIncome(void * data);

		/**
		 * Only can change it when motor is not running.
		 */
		void setMaxSpinsQuantity(unsigned int);

		void resetCurrentSpinsQuantity();

		int getAngularVelocity() const;
		unsigned int getMaxSpinsQuantity() const;
		unsigned int getCurrentSpinsQuantity() const;
		unsigned int getSpinsAtStop() const;

		void incrementCurrentSpinsQuantity();

		int incrementAngularVelocity();
		int decrementAngularVelocity();
		void setMaxAngularVelocity(int maxAngularVelocity);
		int getMaxAngularVelocity() const;

		MachineState getState() const;
		RunPhase getPhase() const;
		StopReason getStopReason() const;

		/* Control de velocidad. */
		float getReferenceSpeed() const;
		float getMeasuredSpeed() const;
		int getOutputUnits() const;
		float getKp() const;
		float getKi() const;
		float getKd() const;
		float getMinSpeed() const;
		float getMaxSpeed() const;
		float getAccel() const;
		void setControlGains(float kp, float ki, float kd, float minSpeed,
		                     float maxSpeed, float accel);
		void saveControlGains();

		/* Acciones de la máquina de estados. */
		void startMachine();   // IDLE -> RUNNING
		void pause();          // RUNNING -> PAUSED
		void resume();         // PAUSED -> RUNNING
		void restart();        // COMPLETED -> RUNNING (resetea)
		void stopByOperator(); // RUNNING/PAUSED -> STOPPED (conserva)
		void acknowledge();    // STOPPED -> IDLE (resetea)
		void paperCut(bool upper); // RUNNING/PAUSED -> STOPPED (papel)
		void enterTest();      // IDLE -> TEST
		void exitTest();       // TEST -> IDLE

		/* Ramplas de velocidad (usadas por el timer). */
		void startRamp();
		void stopRamp();

		Commodity getPaperUpStatus() const;
		Commodity getPaperDownStatus() const;
};

#endif
