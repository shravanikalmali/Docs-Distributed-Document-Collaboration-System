//--------------------------LLM CODE BEGINS-----------------------------------------------

#ifndef PROTOCOL_H
#define PROTOCOL_H

#include <time.h>
#include <string.h>
#include <arpa/inet.h>  //htonl, ntohl

/* ============================================================================
   UNIVERSAL CONSTANTS
   ============================================================================ */

#define MAX_FILENAME_LEN 256                //max characters in file names
#define MAX_USERNAME_LEN 64
#define MAX_IP_LEN 64                       //max IP string length
#define MAX_PAYLOAD_LEN (1024 * 1024 * 10)  // 10 MB max payload
#define MAX_SENTENCE_LEN (1024 * 100)       // 100 KB max sentence
#define MAX_FILE_SIZE (1024 * 1024 * 100)   // 100 MB max file
#define PAYLOAD_DELIMITER '|'
#define LOCK_TIMEOUT_SECONDS 30             //how long a file lock is valid
//use for server health monitoring->
#define HEALTH_CHECK_INTERVAL 2             // seconds
#define HEARTBEAT_TIMEOUT 10                // seconds
#define METADATA_PERSIST_FILE "nm_metadata.dat"  // File to persist metadata

/* ============================================================================
   REQUEST CODES (Client to NM, or NM to SS)
   ============================================================================ */

// Registration requests
#define REQ_REGISTER_SS 101
#define REQ_REGISTER_CLIENT 102

// Client to NM (general file operations)
#define REQ_VIEW 103
#define REQ_READ 104
#define REQ_CREATE 105
#define REQ_WRITE_LOCK 106
#define REQ_UNDO 107
#define REQ_INFO 108
#define REQ_DELETE 109
#define REQ_STREAM 110
#define REQ_LIST_USERS 111
#define REQ_ADDACCESS 112  //to grant another user access to a file
#define REQ_REMACCESS 113  //to remove another user's access to a file
#define REQ_EXEC 114       //to execute a command file

//bonus (CHECKPOINT)
// Checkpoint operations
#define REQ_CHECKPOINT 115        // Create checkpoint
#define REQ_VIEW_CHECKPOINT 116   // View checkpoint content  
#define REQ_REVERT 117            // Revert to checkpoint
#define REQ_LIST_CHECKPOINTS 118  // List all checkpoints for file

// NM to SS (file operations) [name manager sends these commands to storage server after a client request]
#define REQ_SS_CREATE 201
#define REQ_SS_DELETE 202
#define REQ_SS_READ 203
#define REQ_SS_WRITE_LOCK 204
#define REQ_SS_UPDATE_WORD 205  //tells the storage server to update a specific word in a file
#define REQ_SS_ETIRW 206  //'WRITE' spelled backwards-> a reverse write operation. Used to finalise a write lock or perform the reverse (undo) of an update.
#define REQ_SS_STREAM 207
#define REQ_SS_UNDO 208
#define REQ_SS_INFO 209  //requests info/metadata from SS
#define REQ_SS_EXEC 210

//Storage server checkpoint operations
// Storage Server checkpoint operations
#define REQ_SS_CREATE_CHECKPOINT 211   // Create checkpoint on SS
#define REQ_SS_VIEW_CHECKPOINT 212     // View checkpoint on SS
#define REQ_SS_REVERT_CHECKPOINT 213   // Revert file on SS
#define REQ_SS_LIST_CHECKPOINTS 214    // List checkpoints on SS

// Health check
#define REQ_HEARTBEAT 300  //used for periodic heartbeat messages to check if a node is alive.

/* ============================================================================
   RESPONSE CODES (Server to Client)
   ============================================================================ */

#define RESP_OK 200
#define RESP_ERR_FILE_NOT_FOUND 404
#define RESP_ERR_UNAUTHORIZED 403
#define RESP_ERR_SENTENCE_LOCKED 423
#define RESP_ERR_FILE_EXISTS 409
#define RESP_ERR_INVALID_SENTENCE_INDEX 415
#define RESP_ERR_INVALID_WORD_INDEX 416
#define RESP_ERR_INVALID_SESSION_TOKEN 422
#define RESP_ERR_ACCESS_DENIED 403
#define RESP_ERR_SERVER_ERROR 500
#define RESP_ERR_CONNECTION_LOST 503
#define RESP_ERR_OPERATION_TIMEOUT 504
#define RESP_ERR_DELIMITER_PARSING_FAILED 507
#define RESP_ERR_INVALID_INDEX 400
#define RESP_ERR_NO_UNDO_HISTORY 412
#define RESP_ERR_NO_FILES 404
#define RESP_ERR_WRITE_PERMISSION_DENIED 405

/* ============================================================================
   NETWORK MESSAGE FORMAT
   ============================================================================ */

// Fixed-header format (8 bytes total)
typedef struct {
    int command_code;       // 4 bytes (network byte order) eg. REQ_READ, etc.
    int payload_length;     // 4 bytes (network byte order) i.e. size of following data in types.
} MessageHeader;

// Payload is variable-length char array following the header
// Fields are delimited by PAYLOAD_DELIMITER ('|')

/* ============================================================================
   PERMISSION LEVELS
   ============================================================================ */

#define PERM_READ 0
#define PERM_WRITE 1

/* ============================================================================
   FLAG DEFINITIONS
   ============================================================================ */

#define FLAG_NONE 0
#define FLAG_ALL (-1)         // -a flag (view all files)
#define FLAG_LONG 1           // -l flag (long format)
#define FLAG_READ 0           // -R flag (read permission)
#define FLAG_WRITE 1          // -W flag (write permission)


/* ============================================================================
   HELPER FUNCTIONS FOR SERIALIZATION
   ============================================================================ */

// Convert int to network byte order and append to buffer
static inline void append_int_to_payload(char *payload, int value, int *offset) {
    unsigned int net_value = htonl(value);  //converts value to network byte order
    memcpy(payload + *offset, &net_value, sizeof(int));  //copies it to payload at current position offest
    *offset += sizeof(int);  //increments offset to next write position
}

// Extract int from network byte order
static inline int extract_int_from_payload(const char *payload, int *offset) {
    unsigned int net_value;
    memcpy(&net_value, payload + *offset, sizeof(int));
    *offset += sizeof(int);
    return (int)ntohl(net_value);   //converts back from network byte order to host byte order
}

// Append string to payload with delimiter
static inline void append_string_to_payload(char *payload, const char *str, int *offset) {
    int len = strlen(str);
    memcpy(payload + *offset, str, len);
    *offset += len;
    if (*offset < MAX_PAYLOAD_LEN - 1) {
        payload[(*offset)++] = PAYLOAD_DELIMITER;  //adds a "|" delimiter afterward and move the offset accordingly
    }
}

// Extract string from payload (up to next delimiter or end)
static inline void extract_string_from_payload(const char *payload, int payload_len, 
                                                char *output, int *offset) {
    int start = *offset;
    int end = start;
    
    while (end < payload_len && payload[end] != PAYLOAD_DELIMITER) {   //reads from payload until the next | or end of payload
        end++;
    }
    
    int len = end - start;
    if (len > 0) {
        strncpy(output, payload + start, len);
        output[len] = '\0';
    } else {
        output[0] = '\0';
    }
    
    *offset = end + 1;  // Skip the delimiter
}

/* ============================================================================
   PAYLOAD FORMAT SPECIFICATIONS
   ============================================================================ */

/*
 * REQ_REGISTER_SS:
 * Payload: <ip>|<nm_port>|<client_port>|<file1,file2,file3,...>|
 * Example: "192.168.1.100|9999|8000|file1.txt,file2.txt|"
 */

/*
 * REQ_REGISTER_CLIENT:
 * Payload: <username>|
 * Example: "alice|"
 */

/*
 * REQ_VIEW:
 * Payload: <username>|<flags>|
 * Flags: 0=none, 1=-l, -1=-a, -2=-al
 * Example: "alice|0|"
 */

/*
 * REQ_READ:
 * Payload: <username>|<filename>|
 * Example: "alice|document.txt|"
 */

/*
 * REQ_CREATE:
 * Payload: <username>|<filename>|
 * Example: "alice|newfile.txt|"
 */

/*
 * REQ_WRITE_LOCK:
 * Payload: <username>|<filename>|<sentence_index>|
 * Example: "alice|document.txt|0|"
 */

/*
 * REQ_SS_UPDATE_WORD:
 * Payload: <filename>|<word_index>|<session_token>|<content>|
 * Example: "document.txt|2|token123abc|hello|"
 */

/*
 * REQ_SS_ETIRW:
 * Payload: <filename>|<session_token>|<username>|<sentence_index>|
 * Example: "document.txt|token123abc|alice|0|"
 */

/*
 * REQ_STREAM:
 * Payload: <username>|<filename>|
 * Example: "alice|document.txt|"
 */

/*
 * REQ_ADDACCESS:
 * Payload: <username>|<filename>|<target_user>|<perm_type>|
 * perm_type: 0 = read, 1 = write
 * Example: "alice|document.txt|bob|0|"
 */

/*
 * REQ_REMACCESS:
 * Payload: <username>|<filename>|<target_user>|
 * Example: "alice|document.txt|bob|"
 */

/*
 * REQ_EXEC:
 * Payload: <username>|<filename>|
 * Example: "alice|commands.txt|"
 */

/*
 * REQ_UNDO:
 * Payload: <username>|<filename>|
 * Example: "alice|document.txt|"
 */

/*
 * REQ_DELETE:
 * Payload: <username>|<filename>|
 * Example: "alice|oldfile.txt|"
 */

/*
 * REQ_INFO:
 * Payload: <username>|<filename>|
 * Example: "alice|document.txt|"
 */

/*
 * REQ_LIST_USERS:
 * Payload: <username>|
 * Example: "alice|"
 */

 /*
 * CHECKPOINT COMMANDS PAYLOAD FORMATS
 */

/*
 * REQ_CHECKPOINT:
 * Payload: <username>|<filename>|<checkpoint_tag>|
 * Example: "alice|document.txt|version1|"
 */

/*
 * REQ_VIEW_CHECKPOINT:
 * Payload: <username>|<filename>|<checkpoint_tag>|
 * Example: "alice|document.txt|version1|"
 */

/*
 * REQ_REVERT:
 * Payload: <username>|<filename>|<checkpoint_tag>|
 * Example: "alice|document.txt|version1|"
 */

/*
 * REQ_LIST_CHECKPOINTS:
 * Payload: <username>|<filename>|
 * Example: "alice|document.txt|"
 */

/*
 * Storage Server Checkpoint Commands:
 * REQ_SS_CREATE_CHECKPOINT: <filename>|<checkpoint_tag>|<username>|
 * REQ_SS_VIEW_CHECKPOINT: <filename>|<checkpoint_tag>|
 * REQ_SS_REVERT_CHECKPOINT: <filename>|<checkpoint_tag>|
 * REQ_SS_LIST_CHECKPOINTS: <filename>|
 */

/* ============================================================================
   RESPONSE PAYLOAD FORMATS
   ============================================================================ */

/*
 * RESP_OK (general):
 * Payload: <status_message>|
 * Example: "File created successfully|"
 */

/*
 * RESP_OK (for REQ_WRITE_LOCK):
 * Payload: <ss_ip>|<ss_client_port>|<session_token>|
 * Example: "192.168.1.100|8000|token123abc|"
 */

/*
 * RESP_OK (for REQ_READ):
 * Payload: <ss_ip>|<ss_client_port>|
 * Example: "192.168.1.100|8000|"
 */

/*
 * RESP_OK (for REQ_STREAM):
 * Payload: <ss_ip>|<ss_client_port>|
 * Example: "192.168.1.100|8000|"
 */

/*
 * Error Response:
 * Payload: <error_message>|
 * Example: "File not found: document.txt|"
 */

#endif // PROTOCOL_H


//--------------------------LLM CODE ENDS-----------------------------------------------