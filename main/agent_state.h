// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <stddef.h>
#include "board.h"
// Only accepts state events published by the active conversation agent.
bool agent_state_parse(const char *channel, const char *sender, const char *expected_channel,
                       const char *expected_sender, const void *bytes, size_t length,
                       agent_state_event_t *event);
