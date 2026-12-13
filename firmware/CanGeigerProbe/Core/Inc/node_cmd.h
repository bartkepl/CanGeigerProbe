/**
 * @file    node_cmd.h
 * @brief   Dyspozytor komend REQUEST (CanBusCommon) wezla CanGeigerProbe.
 */
#ifndef NODE_CMD_H
#define NODE_CMD_H

#include "wsc_can.h"

#ifdef __cplusplus
extern "C" {
#endif

/** Obsluga ramki REQUEST; ramki do innych wezlow sa pomijane. */
void node_cmd_handle(const wsc_frame_t *f);

#ifdef __cplusplus
}
#endif

#endif /* NODE_CMD_H */
