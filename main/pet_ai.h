#pragma once
#include "cJSON.h"
#include <stdbool.h>
cJSON *pet_ai_request(bool balance,const char *prompt,const char **error);
