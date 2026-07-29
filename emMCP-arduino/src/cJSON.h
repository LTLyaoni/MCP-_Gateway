/* Arduino IDE exposes src/ as include path but not src/utility/.
   This wrapper lets sketches do #include <cJSON.h>. */
#include "utility/cJSON.h"
