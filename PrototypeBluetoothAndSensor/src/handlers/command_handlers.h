#ifndef COMMAND_HANDLERS_HEADER
#define COMMAND_HANDLERS_HEADER

#ifdef __cplusplus
extern "C" {
#endif

#include "protocol/command_dispatcher.h"

/**
 * @brief Application-layer command handlers.
 * Each handler is pre-wired to the application modules it needs (typed accessors such as
 * config_get(), ring buffer API, ...): the dispatcher routes requests to them and carries
 * no dependency. They never touch the transport or the wire format.
 * Implemented in C++ (application types), C linkage (handler table consumed by the C
 * dispatcher).
 */

/**
 * @brief Static mapping of the implemented handlers, indexed by the command_t enum
 * value: the execution-side source of truth of the command set (defined in
 * command_handlers.cpp). The dispatcher references it but neither declares nor
 * implements it.
 * A command without an entry is a known-but-unimplemented command (the dispatcher
 * answers NOT_IMPLEMENTED). No runtime registration: the firmware command set is fixed
 * at link time, and this const table lives in flash, not in RAM.
 */
extern const command_handler_fn_t command_handler_table[CMD_UNKNOWN];

/**
 * @brief CMD_GET_INFO handler: answers the device protocol/firmware/hardware identity.
 * Payload grammar: PROT=<n>,FW=<version>,HW=<name>
 * @return ERR_OK
 */
command_error_t cmd_get_info(const command_message_t* request,
                            char* payload,
                            uint16_t payload_capacity,
                            uint16_t* payload_length);

/**
 * @brief CMD_SET_MODE handler: switches the working mode (auto-logging or client/server).
 * Args grammar: auto | server — the OK payload echoes the applied mode token.
 * Applies the mode through the config module accessor (config_get()).
 * @note MUST terminate any active paginated session (protocol doc): no session
 *  subsystem yet, nothing to kill so far.
 * @return ERR_OK, or ERR_BAD_ARGS on unknown mode token
 */
command_error_t cmd_set_mode(const command_message_t* request,
                            char* payload,
                            uint16_t payload_capacity,
                            uint16_t* payload_length);

#ifdef __cplusplus
}
#endif

#endif // COMMAND_HANDLERS_HEADER
