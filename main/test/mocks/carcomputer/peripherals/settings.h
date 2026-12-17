#ifndef CARCOMPUTER_SETTINGS_H
#define CARCOMPUTER_SETTINGS_H

#include <stdbool.h>
#include "../../../../state.h"

bool settings_load(State *state);
bool settings_save(const State *state);
void settings_mock_reset_nvs(void);

#endif //CARCOMPUTER_SETTINGS_H
