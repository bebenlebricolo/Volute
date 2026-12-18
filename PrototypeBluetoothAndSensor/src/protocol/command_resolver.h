#ifndef COMMAND_RESOLVER_HEADER
#define COMMAND_RESOLVER_HEADER

#ifdef __cplusplus
extern "C" {
#endif

#include "commands.h"
#include "stdbool.h"

/**
 * @brief Command Handler lookup table.
 * Lists all available commands and their names in a tight lookup table.
 * Access this table with the enum value.
 */
extern const char* const command_handler_lookup[CMD_UNKNOWN];

/**
 * @brief MessageType command lookup table. Used to decode messages' verb/message kind.
 */
extern const char* const message_type_lookup[MESSAGE_TYPE_UNKNOWN];

/**
 * @brief Command error lookup table. Used to decode/encode the error codes carried by ERR frames.
 * Access this table with the enum value.
 * @note CMD_ERR_OK and CMD_ERR__COMMON_END have no wire name (NULL slots): an ERR frame always
 * carries an actual error code.
 */
extern const char* const command_error_lookup[CMD_ERR_UNKNOWN];

/**
 * @brief retrieves a command name based on its enum (used while parsing)
 * This function won't modify the name [out] parameter if conversion fails.
 * @param[in] type  : enum based command
 * @param[out] name : retrieved command string (left untouched if conversion fails)
 * @return true if conversion succeeded, false otherwise.
 */
bool command_resolver_get_command_name(const command_t command, char const** name);

/**
 * @brief decodes a command based on its name and returns the opcode of that command.
 * @param name parsed name of the command.
 * @return the command opcode value (or CMD_UNKNOWN if none can be found.)
 */
command_t command_resolver_decode_command(const char* name);

/**
 * @brief finds the full c-string name of the incoming message type.
 * This function won't modify the name [out] parameter if conversion fails.
 * @param[in] type  : enum based message type
 * @param[out] name : retrieved message type string (left untouched if conversion fails)
 * @return true if conversion succeeded, false otherwise.
 */
bool command_resolver_get_message_type_name(const message_type_t type, char const** name);

/**
 * @brief decodes incoming message kind from an incoming message.
 * @param name message kind c-string form.
 * @return decoded message kind enum value, or MESSAGE_TYPE_UNKNOWN if name does not match
 * any existing recorded name.
 */
message_type_t command_resolver_decode_message_type(const char* name);

/**
 * @brief finds the full c-string name of an error code (used while encoding ERR frames).
 * This function won't modify the name [out] parameter if conversion fails.
 * @param[in] error : enum based error code
 * @param[out] name : retrieved error code string (left untouched if conversion fails)
 * @return true if conversion succeeded, false otherwise (unknown code or slot without a wire name).
 */
bool command_resolver_get_error_name(const command_error_t error, char const** name);

/**
 * @brief decodes an error code based on its c-string name (used while parsing ERR frames).
 * @param name error code c-string form.
 * @return the decoded error code, or CMD_ERR_UNKNOWN if name does not match any recorded name.
 */
command_error_t command_resolver_decode_error(const char* name);

#ifdef __cplusplus
}
#endif

#endif // COMMAND_RESOLVER_HEADER