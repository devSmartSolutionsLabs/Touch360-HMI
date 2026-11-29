#ifndef HMI_HELPERS_HPP
#define HMI_HELPERS_HPP

/*
 * set_visible se envía con type:"widget" (manual V2.5RC, sección 3.2).
 * Se centraliza aquí para poder registrar el TX durante la depuración.
 */

bool hmi_set_image_visible(const char *widget, bool visible);
bool hmi_set_progress(const char *widget, int percent);
bool hmi_set_radio(const char *widget, bool checked);
bool hmi_set_spinner(const char *widget, int d0, int d1, int d2, int d3);
bool hmi_set_slider(const char *widget, int value);

#endif
