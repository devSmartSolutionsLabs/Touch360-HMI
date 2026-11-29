#include "Watcher.hpp"

#include <cstdint>

#include "Motor.hpp"
#include "Status.hpp"
#include "Stone_HMI_Define.h"
#include "hmi_helpers.hpp"

/*
 * Actualizaciones de la página Home usando el API oficial de Stone
 * (Stone_HMI_Define.h) en lugar de messagesQueue.
 * Solo se envía cada valor cuando cambia, para no saturar el UART de la HMI.
 */

Watcher::Watcher(const char *name) : Thread(name) {}

void Watcher::run(void *data) {
    (void)data;

    const TickType_t xDelay = 200 / portTICK_PERIOD_MS;
    Motor *motor = Motor::getInstance();

    String lastDebug;
    String lastStopText;
    String lastStartText;
    String lastSpinsText;
    int lastPercent = -1;
    uint64_t lastColor = 0;
    int lastImgStop = -1;
    bool initialized = false;
    int refreshCounter = 0;

    while (true) {
        vTaskDelay(xDelay);

        if (this->control->view != Control::HOME) {
            continue;
        }

        /* Refresco completo cada ~2 s: si las primeras tramas se enviaron
           antes de que la HMI terminara de arrancar, se reenvían. */
        if (++refreshCounter >= 25) {
            refreshCounter = 0;
            initialized = false;
        }

        const Status status = motor->getStatus();

        String info;
        switch (status) {
            case Status::OFF:
                info = "off";
                break;
            case Status::TEST:
                info = "testing. Velocity " +
                       String(motor->getAngularVelocity());
                break;
            case Status::PAUSED:
                info = "paused";
                break;
            case Status::PAUSED_BY_ERROR:
                info = "paused by error";
                break;
            case Status::RUNNING:
                info = "running. Velocity " +
                       String(motor->getAngularVelocity());
                break;
            case Status::RUNNING_WITH_BREAK:
                info = "runnning with break. Velocity " +
                       String(motor->getAngularVelocity());
                break;
            case Status::HALTED:
                info = "halted";
                break;
            case Status::FINISHED:
                info = "finished";
                break;
            default:
                info = "";
                break;
        }

        /* Al entrar por primera vez, fijar el máximo de la barra a 100. */
        if (!initialized) {
            Stone_HMI_Set_Max("progress_bar", "barProgress", 100.0f);
        }

        String debug = "Motor " + info + ".";
        if (!initialized || debug != lastDebug) {
            Stone_HMI_Set_Text("label", "lbDebug", debug.c_str());
            lastDebug = debug;
        }

        const char *stopText = status == Status::FINISHED ? "Nuevo" : "Parar";
        if (!initialized || lastStopText != stopText) {
            Stone_HMI_Set_Text("button", "btnStop", stopText);
            lastStopText = stopText;
        }

        uint64_t color = lastColor;
        if (status == Status::HALTED || status == Status::FINISHED) {
            color = 4278190334ULL;
        }
        if (!initialized || color != lastColor) {
            Stone_HMI_Set_Color("barProgress", "fg_color", color);
            lastColor = color;
        }

        if (status == Status::PAUSED || status == Status::PAUSED_BY_ERROR) {
            if (!initialized || lastStartText != "Seguir") {
                Stone_HMI_Set_Text("button", "btnStart", "Seguir");
                lastStartText = "Seguir";
            }
        }

        /* Vueltas actuales: se muestran siempre, sea cual sea el estado. */
        String spinsText(motor->getCurrentSpinsQuantity());
        if (!initialized || lastSpinsText != spinsText) {
            Stone_HMI_Set_Text("label", "lblSpinsCurrent", spinsText.c_str());
            lastSpinsText = spinsText;
        }

        int percent = 0;
        const unsigned int maxSpins = motor->getMaxSpinsQuantity();
        if (maxSpins > 0) {
            percent = (int)((motor->getCurrentSpinsQuantity() * 100U +
                             maxSpins / 2U) /
                            maxSpins);
            if (percent > 100) {
                percent = 100;
            }
        }
        if (!initialized || percent != lastPercent) {
            hmi_set_progress("barProgress", percent);
            lastPercent = percent;
        }

        if (status != Status::RUNNING &&
            status != Status::RUNNING_WITH_BREAK) {
            if (!initialized || lastImgStop != 1) {
                hmi_set_image_visible("imgStop", true);
                lastImgStop = 1;
            }
            initialized = true;
            continue;
        }

        if (lastImgStop != 0) {
            hmi_set_image_visible("imgStop", false);
            lastImgStop = 0;
        }
        if (lastStopText != "Parar") {
            Stone_HMI_Set_Text("button", "btnStop", "Parar");
            lastStopText = "Parar";
        }
        if (lastStartText != "Pausar") {
            Stone_HMI_Set_Text("button", "btnStart", "Pausar");
            lastStartText = "Pausar";
        }

        initialized = true;
    }
}

void Watcher::parseIncome(void *data) { (void)data; }
