#ifndef CONTROL_INC
#define CONTROL_INC

#include "Status.hpp"
#include "Queue.h"

#include <Preferences.h>

#ifndef APPLICATION_SERIAL_BUFFER_SIZE
#define APPLICATION_SERIAL_BUFFER_SIZE 512
#endif

enum GloogerEvent {
	LOG,
	STOCK
};

struct Gloog {
	GloogerEvent type;
	time_t unixtime;
	Status status;
	unsigned int data; // optional. Generally spins quantity
};

struct Roll {
	unsigned int maxSpinsQuantity;
	Queue<unsigned int> history;
	String name;
	Preferences preferences;
};

class Control {
	protected:
		static Control * control;
		Control();

		Roll rolls[3];

		Preferences preferences;

	public:
		enum View {
			HOME,
			CONFIGURATION,
			HISTORY,
			CREDITS
		} view;

		// For singleton
		static Control * getInstance();
		Control(Control &other) = delete;
		void operator=(const Control &) = delete;

		/**
		 * To set things for UART buffer and callbacks.
		 */
		void beginSerialPort(HardwareSerial& serial, unsigned long baud = 115200, uint32_t config = SERIAL_8N1, int8_t rxPin = -1, int8_t txPin = -1);

		/**
		 * Make something with message after receiving it via serial port.
		 */
		void processMessage(unsigned char * message, size_t length, bool printable);

		/**
		 * Queue to Glooger.
		 */
		Queue<Gloog> gloogerQueue;

		void setRollQuantity(unsigned int typeIndex, unsigned int position, unsigned int value);

		unsigned int getRollQuantity(unsigned int typeIndex) const;

		void setRollName(unsigned int typeIndex, const char * name);

		String getRollName(unsigned int typeIndex) const;

		void saveMaxVelocity(int maxVelocity);

		int getMaxVelocity();

		// Set and save credentials of network
		void setNetworkPassword(String networkPassword);
		void setNetworkSsid(String networkSsid);

		void addGloog(GloogerEvent event, Status status, unsigned int data = 0);
};

#endif
