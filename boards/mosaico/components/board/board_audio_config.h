// SPDX-License-Identifier: Apache-2.0
#pragma once

// Keep the ES8311 capture layout, RTSA options and MyBot request in sync.
#define MYBOT_CLOUD_AEC 1
#define MYBOT_LOCAL_AEC (!MYBOT_CLOUD_AEC)
#define MYBOT_AI_QOS 1
#define MYBOT_CAPTURE_CHANNELS (MYBOT_CLOUD_AEC ? 2 : 1)
