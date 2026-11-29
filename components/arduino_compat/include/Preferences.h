#ifndef PREFERENCES_COMPAT_H
#define PREFERENCES_COMPAT_H

#include <cstddef>
#include <cstdint>

#include "Arduino.h"
#include "nvs.h"

class Preferences {
   public:
    bool begin(const char *name, bool read_only = false);
    void end();

    unsigned int getUInt(const char *key, unsigned int default_value = 0);
    unsigned int getUInt(const char *key, unsigned int default_value = 0) const;
    int getInt(const char *key, int default_value = 0);
    size_t putUInt(const char *key, unsigned int value);
    size_t putInt(const char *key, int value);

    String getString(const char *key, const char *default_value = "");
    size_t putString(const char *key, const String &value);
    size_t putString(const char *key, const char *value);

   private:
    nvs_handle_t handle_ = 0;
    bool open_ = false;
};

#endif
