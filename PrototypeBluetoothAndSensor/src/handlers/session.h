#ifndef SESSION_HEADER
#define SESSION_HEADER

#ifdef __cplusplus
extern "C" {
#endif

#include "protocol/commands.h"
#include <stdbool.h>
#include <stdint.h>

/**
 * @brief Paginated transfer session module (see docs/BluetoothLinkProtocol.md, "Paginated transfer").
 * The protocol allows a single exclusive paginated session, shared across all transports:
 * the state lives here, in this module — never in a file-static of the handlers — so that both
 * the command handlers (which open/serve the session) and the dispatcher (which routes NEXT
 * frames and enforces the single-shot rule) can reach it through the accessors below.
 * Pure C, like the other application modules; single cooperative execution context (no ISR/RTOS).
 */

/**
 * @brief Encodes the remaining work to be done while sending out temperature samples
 * Note: the start and end indices are set once, when we start a new long running session.
 * The current_page *IS* the cursor.
 */
typedef struct
{
    uint16_t start_index;          /**< Start index of the samples to be sent over the wire.
                                        Indices point at sample id, not their index in the ring buffer. */
    uint16_t end_index;            /**< End index of the sample range to be sent.                       */
    uint16_t current_page;         /**< Records where we stopped                                        */
    uint8_t samples_size_per_page; /**< This field is a function of the output buffer length.
                                        This works only while the transport can accept at least more than 1 whole sample */
} pending_samples_range_t;

/**
 * @brief Stores a memory bank of pending data (because only one active session can be used at any time,
 * we can stuff all the data into the same area)
 *
 * Note: for now this union is small and overkill, but that will be the pattern for future new pending_<...>_t types.
 */
typedef union
{
    pending_samples_range_t sample_range_query;
    // TBD: Add new masked fields here
} pending_data_t;

/**
 * @brief Used to encode the current active session.
 * Based on the command field, we can fetch the relevant code section.
 */
typedef struct
{
    bool active;         // Sets whenever a session is opened and active
    command_t command;   // Records the command op code used to open the session (this determines the mask we should use to read the data field - a sort
                         // of typed union)
    pending_data_t data; // stores the pending data to be handled in the "NEXT" commands.
} command_session_t;

/**
 * @brief Typed access to the single session instance (same pattern as config_get()).
 * @return the session instance
 */
command_session_t* session_get(void);

/**
 * @brief Whether a paginated session is currently open.
 * The dispatcher uses this to answer ERR|NEXT|<SEQ>|BAD_STATE on a NEXT with no open session,
 * and to reject single-shot commands with CMD_ERR_PAGINATED_SESSION_OPEN.
 * @return true if a session is active
 */
bool session_is_active(void);

/**
 * @brief The command that opened the current session (used by the dispatcher to route NEXT
 * frames to the right handler and to answer with the session's command name).
 * @return the owner command, or CMD_UNKNOWN when no session is active
 */
command_t session_owner_command(void);

/**
 * @brief Clears session data (sets everything back to defaults).
 * Used when finalizing a session (after the last "NEXT"), by CMD_CANCEL_PAGINATED_SESSION,
 * by CMD_SET_MODE / CMD_CLEAR_MEMORY, and on transport drop (protocol doc).
 */
void session_clear(void);

#ifdef __cplusplus
}
#endif

#endif // SESSION_HEADER
