#ifndef LINE_PARSER_HEADER
#define LINE_PARSER_HEADER

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief
 *
 */
typedef enum
{
    LINE_PARSER_ERROR_0K,       // Parsing went well, good job.
    LINE_PARSER_ERROR_INVALID,  // Invalid line structure
    LINE_PARSER_ERROR_UNKNOWN,  // ?
} line_parser_error_t;


line_parser_error_t line_parser_parse(char * buffer);



#ifdef __cplusplus
}
#endif

#endif // LINE_PARSER_HEADER