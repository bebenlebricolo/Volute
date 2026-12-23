#ifndef SESSION_HEADER
#define SESSION_HEADER

#ifdef __cplusplus
extern "C" {
#endif

#include "protocol/commands.h"
#include <stdbool.h>
#include <stdint.h>

#define PAGINATED_SESSION_STR "PAGINATED"
#define NON_PAGINATED_SESSION_STR "NORMAL"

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
 * @brief Typed access to the single session instance (owned by this module, see session.c).
 * @return the session instance
 */
command_session_t* session_get(void);

// ########################################################################################################
// ########################################################################################################

/**
 * @brief Used to configure the session instance cleared event, used when the session is implicitly cleared
 * by a command (such as CMD_SET_MODE) which overrides the current paginated session and cancels it.
 */
typedef void (*session_cleared_event_handler_t)(void);
typedef void (*session_opened_event_handler_t)(void);  // Complementary handler

/**
 * @brief used to configure the session handling events.
 */
typedef struct
{
    /**
     * @brief Fired whenever the session is cleared via the session_clear() function.
     * This is used to notify client code a session has been removed/cleared.
     * It'll likely trigger an EVT-like command on all channels to let listeners know the pending session is cleared.
     */
    session_cleared_event_handler_t session_cleared_event;

    /**
     * @brief for now this handler won't be triggered automatically as the session is accessed in read/write mode.
     *
     * So the only "temporary fix" that we have is to explicitly instruct the session handler to send the event AFTER a new session is created.
     * This is done through the:
     * ```
     * command_session_t * session = session_get();
     * session->active = true;
     * session->command = CMD_....;
     * session->data = <pending_data_t union override>
     *
     * session_notify_session_created(); // Here!
     * ```
     */
    session_opened_event_handler_t session_opened_event;
} session_event_handlers_t;

/**
 * @brief sets of replaces the existing event handlers for the session instance.
 * If handlers are both set to NULL, it means we are intentionally REMOVING handlers.
 * NOTE: In the future, if we need to conditionally trigger events or temporary disable them, this can either be done via this
 * configuration function or directly within the handlers themselves.
 *
 * @param[in] handlers structure containing the new events to wire
 * @returns true: internal event configuration was replaced; false: configuration couldn't be replaced (probably null handles somewhere, check your pointers)
 */
bool session_event_handlers_config(const session_event_handlers_t * const handlers);

/**
 * @brief small shortcut implementation to clear event handlers configuration (resets pointers)
 */
bool session_event_handlers_clear(void);

// ########################################################################################################
// ########################################################################################################

/**
 * @brief Whether a paginated session is currently open.
 * The dispatcher uses this to answer ERR|NEXT|<SEQ>|BAD_STATE on a NEXT with no open session,
 * and to reject single-shot commands with CMD_ERR_PAGINATED_SESSION_OPEN.
 * @return true if a session is active
 */
bool session_is_active(void);

/**
 * @brief calls the session opened event handler, if it is configured.
 */
void session_notify_session_created(void);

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
 *
 * @param[in] notify: if set, this function will try to send the session cleared notification.
 * This can be used to let listeners know that the session has been forcefully closed.
 */
void session_clear(bool notify);

#ifdef __cplusplus
}
#endif

#endif // SESSION_HEADER
