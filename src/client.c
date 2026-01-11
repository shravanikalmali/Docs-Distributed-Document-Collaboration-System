//---------------------------------LLM CODE BEGINS--------------------------------------------------

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <arpa/inet.h>
#include <sys/socket.h>
#include <errno.h>
#include <ctype.h>
#include "signal.h"
#include "protocol.h"
#include "utils.h"

// At the start of execute_write function:
void signal_handler(int sig) {
    fprintf(stderr, "CRASH DETECTED in WRITE mode! Signal: %d\n", sig);
    exit(1);
}


/* ============================================================================
   CLIENT STATE
   ============================================================================ */

typedef struct {
    char username[MAX_USERNAME_LEN];
    char nm_ip[MAX_IP_LEN];
    int nm_port;
    int nm_socket;
} ClientState;

ClientState g_client_state;

/* ============================================================================
   EPHEMERAL CONNECTION HELPERS
   ============================================================================ */

/**
 * create_connection_to_nm: Create ephemeral connection to Name Server
 * Returns socket fd on success, -1 on failure
 */
int create_connection_to_nm(void) {
    int nm_socket = socket(AF_INET, SOCK_STREAM, 0);
    if (nm_socket < 0) {
        fprintf(stderr, "Failed to create socket\n");
        return -1;
    }
    
    struct sockaddr_in nm_addr;
    nm_addr.sin_family = AF_INET;
    nm_addr.sin_port = htons(g_client_state.nm_port);
    inet_pton(AF_INET, g_client_state.nm_ip, &nm_addr.sin_addr);
    
    if (connect(nm_socket, (struct sockaddr *)&nm_addr, sizeof(nm_addr)) < 0) {
        fprintf(stderr, "Failed to connect to Name Server\n");
        close(nm_socket);
        return -1;
    }
    
    return nm_socket;
}

/**
 * create_connection_to_ss: Create ephemeral connection to Storage Server
 * Returns socket fd on success, -1 on failure
 */
int create_connection_to_ss(const char *ss_ip, int ss_port) {
    int ss_socket = socket(AF_INET, SOCK_STREAM, 0);
    if (ss_socket < 0) {
        fprintf(stderr, "Failed to create socket for SS connection\n");
        return -1;
    }
    
    struct sockaddr_in ss_addr;
    ss_addr.sin_family = AF_INET;
    ss_addr.sin_port = htons(ss_port);
    inet_pton(AF_INET, ss_ip, &ss_addr.sin_addr);
    
    if (connect(ss_socket, (struct sockaddr *)&ss_addr, sizeof(ss_addr)) < 0) {
        fprintf(stderr, "Failed to connect to Storage Server at %s:%d\n", ss_ip, ss_port);
        close(ss_socket);
        return -1;
    }
    
    return ss_socket;
}

/* ============================================================================
   COMMAND PARSING
   ============================================================================ */

/* Forward declarations */
int execute_create(const char *filename);
int execute_read(const char *filename);
int execute_write(const char *filename, int sentence_index);
int execute_delete(const char *filename);
int execute_undo(const char *filename);
int execute_info(const char *filename);
int execute_view(const char *option);
int execute_list(void);
int execute_addaccess(const char *perm, const char *filename, const char *username);
int execute_remaccess(const char *filename, const char *username);
int execute_stream(const char *filename);
int execute_exec(const char *filename);
//bonus (CHECKPOINT)
int execute_checkpoint(const char *filename, const char *tag);
int execute_view_checkpoint(const char *filename, const char *tag);
int execute_revert(const char *filename, const char *tag);
int execute_list_checkpoints(const char *filename);

/* ============================================================================
   HELPER FUNCTIONS
   ============================================================================ */

/**
 * Validates if a string contains only digits (and optional leading negative sign)
 * Returns 1 if valid number, 0 otherwise
 */
int is_valid_number(const char *str) {
    if (!str || *str == '\0') {
        return 0;  // Empty string is not valid
    }
    
    // Allow optional negative sign at the start
    int i = 0;
    if (str[i] == '-') {
        i++;
        if (str[i] == '\0') {
            return 0;  // Just a minus sign is not valid
        }
    }
    
    // Check that all remaining characters are digits
    while (str[i] != '\0') {
        if (!isdigit((unsigned char)str[i])) {
            return 0;  // Non-digit character found
        }
        i++;
    }
    
    return 1;  // All characters are valid
}

int parse_and_execute_command(const char *command_line) {
    if (!command_line || strlen(command_line) == 0) {
        return 0;
    }
    
    // Make a copy for parsing
    char command_copy[1024];
    strncpy(command_copy, command_line, sizeof(command_copy) - 1);
    command_copy[sizeof(command_copy) - 1] = '\0';
    
    // Remove trailing newline
    if (command_copy[strlen(command_copy) - 1] == '\n') {
        command_copy[strlen(command_copy) - 1] = '\0';
    }
    
    // Parse command
    char *token = strtok(command_copy, " ");  //finds first token (word) in command_copy till the space character which is eg. CREATE, VIEW, etc.
    if (!token) {
        return 0;
    }
    
    if (strcmp(token, "EXIT") == 0 || strcmp(token, "QUIT") == 0) {
        return -1;  // Signal to exit
    }
    
    if (strcmp(token, "CREATE") == 0) {
        char *filename_ptr = strtok(NULL, " ");  //now from where we left we continue and the next word i.e. report.txt for example is parsed
        if (filename_ptr) {
            char filename[256];
            strncpy(filename, filename_ptr, sizeof(filename) - 1);
            filename[sizeof(filename) - 1] = '\0';
            execute_create(filename);
        } else {
            fprintf(stderr, "Error: CREATE requires filename\n");
        }
        return 0;
    }
    
    if (strcmp(token, "READ") == 0) {
        char *filename_ptr = strtok(NULL, " ");
        if (filename_ptr) {
            char filename[256];
            strncpy(filename, filename_ptr, sizeof(filename) - 1);
            filename[sizeof(filename) - 1] = '\0';
            execute_read(filename);
        } else {
            fprintf(stderr, "Error: READ requires filename\n");
        }
        return 0;
    }
    
    if (strcmp(token, "VIEW") == 0) {
        // Concatenate all remaining tokens to support space-separated flags
        // E.g., "VIEW -a -l" should work like "VIEW -al"
        char option[256] = "";
        char *flag = strtok(NULL, " ");
        while (flag != NULL) {
            if (strlen(option) > 0) {
                strcat(option, " ");
            }
            strncat(option, flag, sizeof(option) - strlen(option) - 1);
            flag = strtok(NULL, " ");
        }
        execute_view(strlen(option) > 0 ? option : NULL);
        return 0;
    }
    
    if (strcmp(token, "LIST") == 0) {
        execute_list();
        return 0;
    }
    
    if (strcmp(token, "DELETE") == 0) {
        char *filename_ptr = strtok(NULL, " ");
        if (filename_ptr) {
            char filename[256];
            strncpy(filename, filename_ptr, sizeof(filename) - 1);
            filename[sizeof(filename) - 1] = '\0';
            execute_delete(filename);
        } else {
            fprintf(stderr, "Error: DELETE requires filename\n");
            fprintf(stderr, "Usage: DELETE <filename>\n");
        }
        return 0;
    }
    
    if (strcmp(token, "UNDO") == 0) {
        char *filename_ptr = strtok(NULL, " ");
        if (filename_ptr) {
            char filename[256];
            strncpy(filename, filename_ptr, sizeof(filename) - 1);
            filename[sizeof(filename) - 1] = '\0';
            execute_undo(filename);
        } else {
            fprintf(stderr, "Error: UNDO requires filename\n");
            fprintf(stderr, "Usage: UNDO <filename>\n");
        }
        return 0;
    }
    
    if (strcmp(token, "INFO") == 0) {
        char *filename_ptr = strtok(NULL, " ");
        if (filename_ptr) {
            char filename[256];
            strncpy(filename, filename_ptr, sizeof(filename) - 1);
            filename[sizeof(filename) - 1] = '\0';
            execute_info(filename);
        } else {
            fprintf(stderr, "Error: INFO requires filename\n");
            fprintf(stderr, "Usage: INFO <filename>\n");
        }
        return 0;
    }
    
    if (strcmp(token, "ADDACCESS") == 0) {  //eg. ADDACCESS R notes.txt Saloni -> Give user Saloni Read(R) access to file notes.txt
        char *perm_ptr = strtok(NULL, " ");
        char *filename_ptr = strtok(NULL, " ");
        char *username_ptr = strtok(NULL, " ");
        if (perm_ptr && filename_ptr && username_ptr) {
            char perm[16];
            char filename[256];
            char username[MAX_USERNAME_LEN];
            strncpy(perm, perm_ptr, sizeof(perm) - 1);
            perm[sizeof(perm) - 1] = '\0';
            strncpy(filename, filename_ptr, sizeof(filename) - 1);
            filename[sizeof(filename) - 1] = '\0';
            strncpy(username, username_ptr, sizeof(username) - 1);
            username[sizeof(username) - 1] = '\0';
            execute_addaccess(perm, filename, username);
        } else {
            fprintf(stderr, "Error: ADDACCESS requires perm, filename, and username\n");
            fprintf(stderr, "Usage: ADDACCESS <R|W> <filename> <username>\n");
        }
        return 0;
    }
    
    if (strcmp(token, "REMACCESS") == 0) {
        char *filename_ptr = strtok(NULL, " ");
        char *username_ptr = strtok(NULL, " ");
        if (filename_ptr && username_ptr) {
            char filename[256];
            char username[MAX_USERNAME_LEN];
            strncpy(filename, filename_ptr, sizeof(filename) - 1);
            filename[sizeof(filename) - 1] = '\0';
            strncpy(username, username_ptr, sizeof(username) - 1);
            username[sizeof(username) - 1] = '\0';
            execute_remaccess(filename, username);
        } else {
            fprintf(stderr, "Error: REMACCESS requires filename and username\n");
            fprintf(stderr, "Usage: REMACCESS <filename> <username>\n");
        }
        return 0;
    }
    
    if (strcmp(token, "WRITE") == 0) {   //eg. WRITE stroy.txt 4 -> Write to the 4th sentence of file story.txt
        char *filename_ptr = strtok(NULL, " ");
        char *sentence_str_ptr = strtok(NULL, " ");
        
        if (filename_ptr && sentence_str_ptr) {
            // Make copies to avoid strtok corruption issues
            char filename[256];
            char sentence_str[32];
            strncpy(filename, filename_ptr, sizeof(filename) - 1);
            filename[sizeof(filename) - 1] = '\0';
            strncpy(sentence_str, sentence_str_ptr, sizeof(sentence_str) - 1);
            sentence_str[sizeof(sentence_str) - 1] = '\0';   //to ensure proper string termination
            
            // Validate that sentence_str is a valid number
            if (!is_valid_number(sentence_str)) {
                fprintf(stderr, "Error: Invalid sentence index '%s'\n", sentence_str);
                fprintf(stderr, "Sentence index must be a non-negative integer\n");
                fprintf(stderr, "Usage: WRITE <filename> <sentence_index>\n");
                return 0;
            }
            
            int sentence_index = atoi(sentence_str);  //atoi->ASCII to interger (so converts "2" to integer 2)
            
            // Additional validation: ensure non-negative
            if (sentence_index < 0) {
                fprintf(stderr, "Error: Sentence index must be non-negative (got %d)\n", sentence_index);
                return 0;
            }
            
            execute_write(filename, sentence_index);
        } else {
            fprintf(stderr, "Error: WRITE requires filename and sentence_index\n");
            fprintf(stderr, "Usage: WRITE <filename> <sentence_index>\n");
        }
        return 0;
    }
    
    if (strcmp(token, "STREAM") == 0) {
        char *filename_ptr = strtok(NULL, " ");
        if (filename_ptr) {
            char filename[256];
            strncpy(filename, filename_ptr, sizeof(filename) - 1);
            filename[sizeof(filename) - 1] = '\0';
            execute_stream(filename);
        } else {
            fprintf(stderr, "Error: STREAM requires filename\n");
            fprintf(stderr, "Usage: STREAM <filename>\n");
        }
        return 0;
    }
    
    if (strcmp(token, "EXEC") == 0) {
        char *filename_ptr = strtok(NULL, " ");
        if (filename_ptr) {
            char filename[256];
            strncpy(filename, filename_ptr, sizeof(filename) - 1);
            filename[sizeof(filename) - 1] = '\0';
            execute_exec(filename);
        } else {
            fprintf(stderr, "Error: EXEC requires filename\n");
            fprintf(stderr, "Usage: EXEC <filename>\n");
        }
        return 0;
    }

    //BONUS (CHECKPOINT)
    // Add to command parsing section in parse_and_execute_command()
    if (strcmp(token, "CHECKPOINT") == 0) {
        char *filename_ptr = strtok(NULL, " ");
        char *tag_ptr = strtok(NULL, " ");
        if (filename_ptr && tag_ptr) {
            char filename[256];
            char tag[64];
            strncpy(filename, filename_ptr, sizeof(filename) - 1);
            filename[sizeof(filename) - 1] = '\0';
            strncpy(tag, tag_ptr, sizeof(tag) - 1);
            tag[sizeof(tag) - 1] = '\0';
            execute_checkpoint(filename, tag);
        } else {
            fprintf(stderr, "Error: CHECKPOINT requires filename and tag\n");
            fprintf(stderr, "Usage: CHECKPOINT <filename> <checkpoint_tag>\n");
        }
        return 0;
    }

    if (strcmp(token, "VIEWCHECKPOINT") == 0) {
        char *filename_ptr = strtok(NULL, " ");
        char *tag_ptr = strtok(NULL, " ");
        if (filename_ptr && tag_ptr) {
            char filename[256];
            char tag[64];
            strncpy(filename, filename_ptr, sizeof(filename) - 1);
            filename[sizeof(filename) - 1] = '\0';
            strncpy(tag, tag_ptr, sizeof(tag) - 1);
            tag[sizeof(tag) - 1] = '\0';
            execute_view_checkpoint(filename, tag);
        } else {
            fprintf(stderr, "Error: VIEWCHECKPOINT requires filename and tag\n");
            fprintf(stderr, "Usage: VIEWCHECKPOINT <filename> <checkpoint_tag>\n");
        }
        return 0;
    }

    if (strcmp(token, "REVERT") == 0) {
        char *filename_ptr = strtok(NULL, " ");
        char *tag_ptr = strtok(NULL, " ");
        if (filename_ptr && tag_ptr) {
            char filename[256];
            char tag[64];
            strncpy(filename, filename_ptr, sizeof(filename) - 1);
            filename[sizeof(filename) - 1] = '\0';
            strncpy(tag, tag_ptr, sizeof(tag) - 1);
            tag[sizeof(tag) - 1] = '\0';
            execute_revert(filename, tag);
        } else {
            fprintf(stderr, "Error: REVERT requires filename and tag\n");
            fprintf(stderr, "Usage: REVERT <filename> <checkpoint_tag>\n");
        }
        return 0;
    }

    if (strcmp(token, "LISTCHECKPOINTS") == 0) {
        char *filename_ptr = strtok(NULL, " ");
        if (filename_ptr) {
            char filename[256];
            strncpy(filename, filename_ptr, sizeof(filename) - 1);
            filename[sizeof(filename) - 1] = '\0';
            execute_list_checkpoints(filename);
        } else {
            fprintf(stderr, "Error: LISTCHECKPOINTS requires filename\n");
            fprintf(stderr, "Usage: LISTCHECKPOINTS <filename>\n");
        }
        return 0;
    }
    
    printf("Unknown command: %s\n", token);
    return 0;
}

/* ============================================================================
   NETWORK OPERATIONS
   ============================================================================ */

int register_with_nm() { //nm means name server here, this function connects the client to the name server, sends a registratin request (username), and waits for an OK response
    log_message(LOG_INFO, "Registering with Name Server at %s:%d",
                g_client_state.nm_ip, g_client_state.nm_port);
    
    int max_retries = 5;
    int retry_delay = 1; // Initial delay in seconds
    int socket_fd = -1;
    
    struct sockaddr_in nm_addr;
    nm_addr.sin_family = AF_INET;
    nm_addr.sin_port = htons(g_client_state.nm_port);
    
    //convert IP string to binary form
    if (inet_pton(AF_INET, g_client_state.nm_ip, &nm_addr.sin_addr) <= 0) {
        fprintf(stderr, "Invalid NM IP address\n");
        return -1;
    }
    
    // Retry loop with exponential backoff
    for (int attempt = 0; attempt < max_retries; attempt++) {
        if (attempt > 0) {
            log_message(LOG_INFO, "Connection attempt %d/%d to Name Server (waiting %d seconds)...", 
                       attempt + 1, max_retries, retry_delay);
            fprintf(stderr, "Retrying connection to Name Server (attempt %d/%d)...\n", 
                   attempt + 1, max_retries);
            sleep(retry_delay);
            retry_delay *= 2; // Exponential backoff: 1, 2, 4, 8, 16 seconds
        }
        
        socket_fd = socket(AF_INET, SOCK_STREAM, 0);  //AF_INET -> IPv4 socket
        if (socket_fd < 0) {
            log_message(LOG_ERROR, "Failed to create socket on attempt %d", attempt + 1);
            if (attempt == max_retries - 1) {
                fprintf(stderr, "Failed to create socket after %d attempts\n", max_retries);
                return -1;
            }
            continue;
        }
        
        //connect to name server
        if (connect(socket_fd, (struct sockaddr *)&nm_addr, sizeof(nm_addr)) < 0) {
            log_message(LOG_WARN, "Connection attempt %d failed: %s", attempt + 1, strerror(errno));
            close(socket_fd);
            socket_fd = -1;
            
            if (attempt == max_retries - 1) {
                fprintf(stderr, "Failed to connect to Name Server at %s:%d after %d attempts\n",
                        g_client_state.nm_ip, g_client_state.nm_port, max_retries);
                fprintf(stderr, "Please ensure the Name Server is running and accessible\n");
                return -1;
            }
            continue;
        }
        
        // Connection successful
        log_message(LOG_INFO, "Connected to Name Server on attempt %d", attempt + 1);
        break;
    }
    
    if (socket_fd < 0) {
        fprintf(stderr, "Failed to establish connection to Name Server\n");
        return -1;
    }
    
    log_message(LOG_INFO, "Connected to Name Server");
    
    // Build registration payload: username|
    char payload[MAX_USERNAME_LEN + 2];
    snprintf(payload, sizeof(payload), "%s|", g_client_state.username);
    
    //sends registration message (header+payload)
    if (send_message(socket_fd, REQ_REGISTER_CLIENT, payload) < 0) {
        fprintf(stderr, "Failed to send registration to NM\n");
        close(socket_fd);
        return -1;
    }
    
    // Receive response
    MessageHeader header;
    char *response = NULL;
    if (recv_message(socket_fd, &header, &response) < 0) {  //receives both the header and the payload on that socket
        fprintf(stderr, "Failed to receive response from NM\n");
        close(socket_fd);
        return -1;
    }
    
    if (header.command_code == RESP_OK) {
        log_message(LOG_INFO, "Successfully registered with Name Server");
        printf("Welcome, %s! You are now connected to the system.\n", 
               g_client_state.username);
    } else {
        fprintf(stderr, "Name Server rejected registration\n");
        if (response) free(response);
        close(socket_fd);
        return -1;
    }
    
    if (response) free(response);
    close(socket_fd);
    
    return 0;
}

/* ============================================================================
   FILE OPERATION HANDLERS
   ============================================================================ */

int execute_create(const char *filename) {
    log_message(LOG_INFO, "CREATE command: %s", filename);
    
    // Validate filename before sending to server
    if (!filename || strlen(filename) == 0) {
        fprintf(stderr, "Error: Filename cannot be empty\n");
        return -1;
    }
    
    if (strlen(filename) >= MAX_FILENAME_LEN) {
        fprintf(stderr, "Error: Filename too long (max %d characters)\n", MAX_FILENAME_LEN - 1);
        return -1;
    }
    
    // Check for protocol-breaking characters (pipe delimiter)
    if (strchr(filename, '|')) {
        fprintf(stderr, "Error: Filename cannot contain pipe character '|'\n");
        return -1;
    }
    
    // Check for path separators (security - prevent directory traversal)
    if (strchr(filename, '/') || strchr(filename, '\\')) {
        fprintf(stderr, "Error: Filename cannot contain path separators ('/' or '\\\\')\n");
        return -1;
    }
    
    // Check for control characters
    for (const char *p = filename; *p; p++) {
        if (*p < 32 || *p == 127) {  // ASCII control characters
            fprintf(stderr, "Error: Filename cannot contain control characters\n");
            return -1;
        }
    }
    
    // Create ephemeral connection to NM
    int nm_socket = create_connection_to_nm();
    if (nm_socket < 0) {
        return -1;
    }
    
    // Build payload: filename|username|
    char payload[512];
    snprintf(payload, sizeof(payload), "%s|%s|", filename, g_client_state.username);
    
    // Send CREATE request
    if (send_message(nm_socket, REQ_CREATE, payload) < 0) {
        fprintf(stderr, "Failed to send CREATE to NM\n");
        close(nm_socket);
        return -1;
    }
    
    // Receive response
    MessageHeader header;
    char *response = NULL;
    if (recv_message(nm_socket, &header, &response) < 0) {
        fprintf(stderr, "Failed to receive response from NM\n");
        close(nm_socket);
        return -1;
    }
    
    if (header.command_code == RESP_OK) {
        printf("File '%s' created successfully!\n", filename);
        log_message(LOG_INFO, "File created: %s", filename);
    } else if (header.command_code == RESP_ERR_FILE_EXISTS) {
        printf("Error: File '%s' already exists\n", filename);
        log_message(LOG_WARN, "File already exists: %s", filename);
    } else {
        printf("Error creating file: %s\n", response ? response : "Unknown error");
        log_message(LOG_ERROR, "CREATE failed: %s", response ? response : "Unknown");
    }
    
    if (response) free(response);
    close(nm_socket);
    return 0;
}

int execute_read(const char *filename) {
    log_message(LOG_INFO, "READ command: %s", filename);
    
    // Create ephemeral connection to NM
    int nm_socket = create_connection_to_nm();
    if (nm_socket < 0) {
        return -1;
    }
    
    // Build payload: filename|username|
    char payload[512];
    snprintf(payload, sizeof(payload), "%s|%s|", filename, g_client_state.username);
    
    // Send READ request
    if (send_message(nm_socket, REQ_READ, payload) < 0) {
        fprintf(stderr, "Failed to send READ to NM\n");
        close(nm_socket);
        return -1;
    }
    
    // Receive response
    MessageHeader header;
    char *response = NULL;
    if (recv_message(nm_socket, &header, &response) < 0) {
        fprintf(stderr, "Failed to receive response from NM\n");
        close(nm_socket);
        return -1;
    }
    
    if (header.command_code != RESP_OK) {
        printf("Error reading file: %s\n", response ? response : "File not found");
        if (response) free(response);
        close(nm_socket);
        return -1;
    }
    
    // Parse SS info from response: ss_ip|ss_client_port|
    char ss_ip[MAX_IP_LEN] = {0};
    int ss_port = 0;
    
    int offset = 0;
    extract_string_from_payload(response, header.payload_length, ss_ip, &offset);
    
    char port_str[16] = {0};
    extract_string_from_payload(response, header.payload_length, port_str, &offset);
    ss_port = atoi(port_str);
    
    if (response) free(response);
    close(nm_socket);
    
    log_message(LOG_INFO, "SS location: %s:%d", ss_ip, ss_port);
    
    // Create ephemeral connection to Storage Server
    int ss_socket = create_connection_to_ss(ss_ip, ss_port);
    if (ss_socket < 0) {
        return -1;
    }
    
    log_message(LOG_INFO, "Connected to Storage Server");
    
    // Build payload for SS_READ: filename|username|
    char ss_payload[512];
    snprintf(ss_payload, sizeof(ss_payload), "%s|%s|", filename, g_client_state.username);
    
    // Send READ request to SS
    if (send_message(ss_socket, REQ_SS_READ, ss_payload) < 0) {
        fprintf(stderr, "Failed to send READ to SS\n");
        close(ss_socket);
        return -1;
    }
    
    // FIXED: Receive response from Storage Server using recv_message
    char *file_content = NULL;
    if (recv_message(ss_socket, &header, &file_content) < 0) {
        fprintf(stderr, "Failed to receive file content from Storage Server\n");
        close(ss_socket);
        return -1;
    }
    
    if (header.command_code == RESP_OK) {
        printf("\n--- File Content ---\n");
        if (file_content && strlen(file_content) > 0) {
            printf("%s", file_content);
        } else {
            printf("(File is empty)");
        }
        printf("\n--- End of File ---\n\n");
        log_message(LOG_INFO, "READ completed: %s", filename);
    } else {
        printf("Error reading file: %s\n", file_content ? file_content : "Unknown error");
    }
    
    if (file_content) free(file_content);
    close(ss_socket);
    
    return 0;
}

int execute_write(const char *filename, int sentence_index) {
    log_message(LOG_INFO, "WRITE command: %s, sentence %d", filename, sentence_index);
    log_message(LOG_DEBUG, "=== WRITE OPERATION START ===");
    
    printf("DEBUG: Starting WRITE for %s sentence %d\n", filename, sentence_index);
    fflush(stdout);

    // Step 1: Connect to NM and request write lock
    log_message(LOG_DEBUG, "Step 1: Connecting to Name Server for write lock");
    printf("DEBUG: Step 1 - Connecting to Name Server\n");
    fflush(stdout);

    // Create ephemeral connection to NM
    int nm_socket = create_connection_to_nm();
    if (nm_socket < 0) {
        return -1;
    }
    log_message(LOG_DEBUG, "Connected to Name Server successfully");
    printf("DEBUG: Connected to Name Server successfully\n");
    fflush(stdout);
    
    // Build payload: filename|username|sentence_index|
    char payload[512];
    snprintf(payload, sizeof(payload), "%s|%s|%d|", filename, g_client_state.username, sentence_index);
    log_message(LOG_DEBUG, "Built WRITE_LOCK payload: '%s'", payload);
    printf("DEBUG: Built NM payload: %s\n", payload);  // ADD THIS
    fflush(stdout);
    
    // Send WRITE_LOCK request
    log_message(LOG_DEBUG, "Sending WRITE_LOCK request to NM");
    printf("DEBUG: Sending WRITE_LOCK to NM\n");  // ADD THIS
    fflush(stdout);
    if (send_message(nm_socket, REQ_WRITE_LOCK, payload) < 0) {
        fprintf(stderr, "Failed to send WRITE_LOCK to NM\n");
        log_message(LOG_ERROR, "Failed to send WRITE_LOCK to NM");
        close(nm_socket);
        return -1;
    }
    log_message(LOG_DEBUG, "WRITE_LOCK request sent successfully");
    printf("DEBUG: WRITE_LOCK sent to NM successfully\n");  // ADD THIS
    fflush(stdout);
    
    // Receive response from NM (should contain SS info)
    log_message(LOG_DEBUG, "Waiting for response from NM");
    printf("DEBUG: Waiting for NM response...\n");  // ADD THIS
    fflush(stdout);

    MessageHeader header;
    char *response = NULL;
    if (recv_message(nm_socket, &header, &response) < 0) {
        fprintf(stderr, "Failed to receive response from NM\n");
        log_message(LOG_ERROR, "Failed to receive response from NM");
        close(nm_socket);
        return -1;
    }
    log_message(LOG_DEBUG, "Received response from NM: code=%d, payload_len=%d", header.command_code, header.payload_length);
    printf("DEBUG: Received NM response - code=%d, payload_len=%d\n", header.command_code, header.payload_length);  // ADD THIS
    fflush(stdout);
    
    if (header.command_code != RESP_OK) {
        printf("Error acquiring write lock: %s\n", response ? response : "Unknown error");
        log_message(LOG_ERROR, "NM rejected write lock: %s", response ? response : "Unknown");
        if (response) free(response);
        close(nm_socket);
        return -1;
    }
    log_message(LOG_DEBUG, "NM approved write lock request");
    printf("DEBUG: NM approved write lock\n");  // ADD THIS
    fflush(stdout);
    
    // Parse SS info from response: ss_ip|ss_client_port|
    char ss_ip[MAX_IP_LEN] = {0};
    int ss_port = 0;
    
    int offset = 0;
    extract_string_from_payload(response, header.payload_length, ss_ip, &offset);
    
    char port_str[16] = {0};
    extract_string_from_payload(response, header.payload_length, port_str, &offset);
    ss_port = atoi(port_str);
    
    log_message(LOG_DEBUG, "Parsed SS info: IP=%s, Port=%d", ss_ip, ss_port);
    printf("DEBUG: Parsed SS info - IP=%s, Port=%d\n", ss_ip, ss_port);  // ADD THIS
    fflush(stdout);
    
    
    if (response) free(response);
    close(nm_socket);
    
    log_message(LOG_INFO, "SS location: %s:%d", ss_ip, ss_port);
    
    // Step 2: Connect directly to Storage Server
    log_message(LOG_DEBUG, "Step 2: Connecting to Storage Server for lock acquisition");
    printf("DEBUG: Step 2 - Connecting to Storage Server at %s:%d\n", ss_ip, ss_port);
    fflush(stdout);

    // Create ephemeral connection to SS
    int ss_socket = create_connection_to_ss(ss_ip, ss_port);
    if (ss_socket < 0) {
        return -1;
    }
    log_message(LOG_DEBUG, "Connected to Storage Server successfully");
    printf("DEBUG: Connected to Storage Server successfully\n");
    fflush(stdout);
    
    log_message(LOG_INFO, "Connected to Storage Server for write lock");
    
    // Build payload for SS_WRITE_LOCK: filename|username|sentence_index|
    char ss_payload[512];
    snprintf(ss_payload, sizeof(ss_payload), "%s|%s|%d|", filename, g_client_state.username, sentence_index);
    log_message(LOG_DEBUG, "Built SS_WRITE_LOCK payload: '%s'", ss_payload);
    printf("DEBUG: Built SS payload: %s\n", ss_payload);  // ADD THIS
    fflush(stdout);
    
    
    // Send write lock request to SS
    log_message(LOG_DEBUG, "Sending WRITE_LOCK request to SS");
    printf("DEBUG: Sending WRITE_LOCK to SS\n");  // ADD THIS
    fflush(stdout);
    if (send_message(ss_socket, REQ_SS_WRITE_LOCK, ss_payload) < 0) {
        fprintf(stderr, "Failed to send WRITE_LOCK to SS\n");
        log_message(LOG_ERROR, "Failed to send WRITE_LOCK to SS");
        close(ss_socket);
        return -1;
    }
    log_message(LOG_DEBUG, "WRITE_LOCK request sent to SS successfully");
    printf("DEBUG: WRITE_LOCK sent to SS successfully\n");  // ADD THIS
    fflush(stdout);
    
    // Receive response from SS (should have session token)
    log_message(LOG_DEBUG, "Waiting for response from SS");
    printf("DEBUG: Waiting for SS response...\n");  // ADD THIS
    fflush(stdout);
    
    char *ss_response = NULL;
    if (recv_message(ss_socket, &header, &ss_response) < 0) {
        fprintf(stderr, "Failed to receive response from SS\n");
        log_message(LOG_ERROR, "Failed to receive response from SS");
        close(ss_socket);
        return -1;
    }
    log_message(LOG_DEBUG, "Received response from SS: code=%d, payload_len=%d", header.command_code, header.payload_length);
    printf("DEBUG: Received SS response - code=%d, payload_len=%d\n", header.command_code, header.payload_length);  // ADD THIS
    fflush(stdout);
    
    if (header.command_code != RESP_OK) {
        printf("Error acquiring write lock on SS: %s\n", ss_response ? ss_response : "Unknown error");
        log_message(LOG_ERROR, "SS rejected write lock: %s", ss_response ? ss_response : "Unknown");
        if (ss_response) free(ss_response);
        close(ss_socket);
        return -1;
    }
    log_message(LOG_DEBUG, "SS approved write lock");
    printf("DEBUG: SS approved write lock\n");  // ADD THIS
    fflush(stdout);
    
    // Extract session token from response
    char session_token[256] = {0};
    offset = 0;
    extract_string_from_payload(ss_response, header.payload_length, session_token, &offset);
    
    log_message(LOG_DEBUG, "Extracted session token: '%s'", session_token);
    printf("DEBUG: Extracted session token: %s\n", session_token);  // ADD THIS
    fflush(stdout);
    
    if (ss_response) free(ss_response);
    
    log_message(LOG_INFO, "Write lock acquired, session token: %s", session_token);
    printf("DEBUG: Write lock acquired successfully!\n");  // ADD THIS
    fflush(stdout);
    
    // Step 3: Read initial sentence content from server
    // First, request to read the sentence content to start editing
    char initial_sentence[MAX_SENTENCE_LEN] = {0};
    char read_payload[512];
    snprintf(read_payload, sizeof(read_payload), "%s|%d|%s|", filename, sentence_index, session_token);
    
    // For now, just initialize with placeholder - in full implementation would read from SS
    strcpy(initial_sentence, "");
    
    // Step 4: Enter write loop - use a separate input buffer to avoid strtok conflicts
    log_message(LOG_DEBUG, "Step 3: Entering write mode for user input");
    printf("\n=== WRITE MODE (Type 'ETIRW' to finish) ===\n");
    printf("Editing sentence %d of %s\n\n", sentence_index, filename);
    printf("Commands:\n");
    printf("  <word_index> <text>\n");
    printf("Example: 1 Im just a mouse.\n\n");
    printf("  ETIRW                  - End edit and release lock\n");
    printf("> ");
    fflush(stdout);
    
    typedef struct {
        int word_index;
        char text[1024];
    } EditOp;
    
    EditOp ops[256];
    int op_count = 0;
    
    char input_line[1024];
    
    while (1) {
        printf("> ");
        fflush(stdout);
    
        if (!fgets(input_line, sizeof(input_line), stdin)) {
            log_message(LOG_DEBUG, "EOF received, exiting write mode");
            break;  // EOF
        }
    
        // Trim newline
        size_t len = strlen(input_line);
        if (len > 0 && input_line[len - 1] == '\n')
            input_line[len - 1] = '\0';
        printf("Client: %s\n", input_line);

        log_message(LOG_DEBUG, "User input: '%s'", input_line);
    
        // Check for ETIRW
        if (strcmp(input_line, "ETIRW") == 0) {
            // User is done — send all edits to server.
            log_message(LOG_INFO, "ETIRW received. Sending %d edits to SS.", op_count);
            log_message(LOG_DEBUG, "Step 4: Committing write operations");
            printf("DEBUG POINT 1: Starting to build ETIRW payload\n"); fflush(stdout);

            // Build payload: filename|sentence_index|session_token| (many ops)
            char etirw_payload[8192];
            printf("DEBUG: ETIRW buffer size: %zu, current length: %zu\n", sizeof(etirw_payload), strlen(etirw_payload)); fflush(stdout);  // ADD THIS
            etirw_payload[0] = '\0';

            printf("DEBUG POINT 2: Building base payload\n"); fflush(stdout);

    
            snprintf(etirw_payload + strlen(etirw_payload),
                     sizeof(etirw_payload) - strlen(etirw_payload),
                     "%s|%d|%s|",
                     filename, sentence_index, session_token);

            log_message(LOG_DEBUG, "Built ETIRW base payload: '%s'", etirw_payload);
            printf("DEBUG POINT 3: Base payload built: %s\n", etirw_payload); fflush(stdout);

            for (int i = 0; i < op_count; i++) {
                printf("DEBUG POINT 4: Adding operation %d\n", i); fflush(stdout);

                char buf[1200];
                snprintf(buf, sizeof(buf), "%d|%s|", ops[i].word_index, ops[i].text);
                printf("DEBUG POINT 5: Operation %d buffer: %s\n", i, buf); fflush(stdout);

                // strncat(etirw_payload, buf,
                //         sizeof(etirw_payload) - strlen(etirw_payload) - 1);
                  
                // Check if we have space
                if (strlen(etirw_payload) + strlen(buf) < sizeof(etirw_payload) - 1) {
                    strcat(etirw_payload, buf);
                    printf("DEBUG POINT 6: Added operation %d successfully\n", i); fflush(stdout);

                } else {
                    fprintf(stderr, "ERROR: ETIRW payload too large!\n");
                    close(ss_socket);
                    return -1;
                }
                log_message(LOG_DEBUG, "Added edit op %d: word_index=%d, text='%s'", i, ops[i].word_index, ops[i].text);
            }
            printf("DEBUG POINT 7: Final payload built, about to send: %s\n", etirw_payload); fflush(stdout);

            
            log_message(LOG_DEBUG, "Final ETIRW payload length: %zu", strlen(etirw_payload));
    
            // Send ETIRW request
            log_message(LOG_DEBUG, "Sending ETIRW request to SS");

            // ADD THE SOCKET STATUS CHECK RIGHT HERE:
            printf("DEBUG: Checking socket status before ETIRW...\n"); fflush(stdout);
            int error = 0;
            socklen_t len = sizeof(error);
            if (getsockopt(ss_socket, SOL_SOCKET, SO_ERROR, &error, &len) < 0) {
                printf("DEBUG: ERROR - Failed to get socket status\n"); fflush(stdout);
            } else if (error != 0) {
                printf("DEBUG: ERROR - Socket has error: %s\n", strerror(error)); fflush(stdout);
            } else {
                printf("DEBUG: Socket status OK\n"); fflush(stdout);
            }


            printf("DEBUG POINT 8: About to call send_message for ETIRW\n"); fflush(stdout);  // ADD THIS

            if (send_message(ss_socket, REQ_SS_ETIRW, etirw_payload) < 0) {
                fprintf(stderr, "Failed to send ETIRW\n");
                log_message(LOG_ERROR, "Failed to send ETIRW to SS");
                close(ss_socket);
                return -1;
            }
            printf("DEBUG POINT 9: ETIRW request sent successfully\n"); fflush(stdout);  // ADD THIS
            log_message(LOG_DEBUG, "ETIRW request sent successfully");
    
            // Response
            log_message(LOG_DEBUG, "Waiting for ETIRW response from SS");
            printf("DEBUG POINT 10: Waiting for ETIRW response from SS\n"); fflush(stdout);  // ADD THIS

            char *ss_response = NULL;
            MessageHeader header;
            if (recv_message(ss_socket, &header, &ss_response) < 0) {
                fprintf(stderr, "Failed to receive ETIRW response\n");
                log_message(LOG_ERROR, "Failed to receive ETIRW response from SS");
                close(ss_socket);
                return -1;
            }
            printf("DEBUG POINT 11: Received ETIRW response: code=%d\n", header.command_code); fflush(stdout);  // ADD THIS
            log_message(LOG_DEBUG, "Received ETIRW response: code=%d, payload='%s'", header.command_code, ss_response ? ss_response : "");
    
            if (header.command_code == RESP_OK) {
                printf("Write Successful!\n");
                log_message(LOG_INFO, "Write operation completed successfully");
                log_message(LOG_DEBUG, "=== WRITE OPERATION END (SUCCESS) ===");
            } else {
                printf("ERROR: %s\n", ss_response ? ss_response : "Unknown");
                log_message(LOG_ERROR, "Write operation failed: %s", ss_response ? ss_response : "Unknown");
                log_message(LOG_DEBUG, "=== WRITE OPERATION END (FAILED) ===");
            }
    
            if (ss_response) free(ss_response);
            close(ss_socket);
            return 0;
        }
    
        // Parse: <index> <text>
        int idx;
        char text[1024];
    
        if (sscanf(input_line, "%d %[^\n]", &idx, text) != 2) {
            printf("Invalid format. Use: <word_index> <text>\n");
            log_message(LOG_DEBUG, "Invalid input format");
            continue;
        }
    
        ops[op_count].word_index = idx;
        strncpy(ops[op_count].text, text, sizeof(ops[op_count].text) - 1);
        ops[op_count].text[sizeof(ops[op_count].text) - 1] = '\0';
        op_count++;
    
        log_message(LOG_INFO, "Queued write op: index=%d text='%s'", idx, text);
        log_message(LOG_DEBUG, "Total queued operations: %d", op_count);
    }
    
    log_message(LOG_DEBUG, "Exiting write mode (unexpected exit)");
    log_message(LOG_DEBUG, "=== WRITE OPERATION END (ABORTED) ===");
    close(ss_socket);
    return 0;
}

int execute_delete(const char *filename) {
    log_message(LOG_INFO, "DELETE command: %s", filename);
    
    // Create ephemeral connection to NM
    int nm_socket = create_connection_to_nm();
    if (nm_socket < 0) {
        return -1;
    }
    
    char payload[512];
    snprintf(payload, sizeof(payload), "%s|%s|", filename, g_client_state.username);
    
    if (send_message(nm_socket, REQ_DELETE, payload) < 0) {
        fprintf(stderr, "Failed to send DELETE\n");
        close(nm_socket);
        return -1;
    }
    
    MessageHeader header;
    char *response = NULL;
    if (recv_message(nm_socket, &header, &response) < 0) {
        fprintf(stderr, "Failed to receive response\n");
        close(nm_socket);
        return -1;
    }
    
    if (header.command_code == RESP_OK) {
        printf("File '%s' deleted successfully!\n", filename);
        log_message(LOG_INFO, "DELETE completed: %s", filename);
    } else {
        printf("Error: %s\n", response ? response : "Delete failed");
    }
    
    if (response) free(response);
    close(nm_socket);
    return 0;
}

int execute_undo(const char *filename) {
    log_message(LOG_INFO, "UNDO command: %s", filename);
    
    // Create ephemeral connection to NM
    int nm_socket = create_connection_to_nm();
    if (nm_socket < 0) {
        return -1;
    }
    
    char payload[512];
    snprintf(payload, sizeof(payload), "%s|%s|", filename, g_client_state.username);
    
    if (send_message(nm_socket, REQ_UNDO, payload) < 0) {
        fprintf(stderr, "Failed to send UNDO\n");
        close(nm_socket);
        return -1;
    }
    
    MessageHeader header;
    char *response = NULL;
    if (recv_message(nm_socket, &header, &response) < 0) {
        fprintf(stderr, "Failed to receive response\n");
        close(nm_socket);
        return -1;
    }
    
    close(nm_socket);
    
    if (header.command_code != RESP_OK) {
        printf("Error: %s\n", response ? response : "UNDO failed");
        if (response) free(response);
        return -1;
    }
    
    char ss_ip[MAX_IP_LEN] = {0};
    int ss_port = 0;
    int offset = 0;
    extract_string_from_payload(response, header.payload_length, ss_ip, &offset);
    char port_str[16] = {0};
    extract_string_from_payload(response, header.payload_length, port_str, &offset);
    ss_port = atoi(port_str);
    
    if (response) free(response);
    
    // Create ephemeral connection to SS
    int ss_socket = create_connection_to_ss(ss_ip, ss_port);
    if (ss_socket < 0) {
        return -1;
    }
    
    // Reuse payload buffer for SS request
    snprintf(payload, sizeof(payload), "%s|", filename);
    
    if (send_message(ss_socket, REQ_SS_UNDO, payload) < 0) {
        fprintf(stderr, "Failed to send UNDO to SS\n");
        close(ss_socket);
        return -1;
    }
    
    char *ss_response = NULL;
    if (recv_message(ss_socket, &header, &ss_response) < 0) {
        fprintf(stderr, "Failed to receive SS response\n");
        close(ss_socket);
        return -1;
    }
    
    if (header.command_code == RESP_OK) {
        printf("File '%s' restored from backup!\n", filename);
        log_message(LOG_INFO, "UNDO completed: %s", filename);
    } else {
        printf("Error: %s\n", ss_response ? ss_response : "UNDO failed");
    }
    
    if (ss_response) free(ss_response);
    close(ss_socket);
    return 0;
}

int execute_info(const char *filename) {
    log_message(LOG_INFO, "INFO command: %s", filename);
    
    // Create ephemeral connection to NM
    int nm_socket = create_connection_to_nm();
    if (nm_socket < 0) {
        return -1;
    }
    
    char payload[512];
    snprintf(payload, sizeof(payload), "%s|", filename);
    
    if (send_message(nm_socket, REQ_INFO, payload) < 0) {
        fprintf(stderr, "Failed to send INFO\n");
        close(nm_socket);
        return -1;
    }
    
    MessageHeader header;
    char *response = NULL;
    if (recv_message(nm_socket, &header, &response) < 0) {
        fprintf(stderr, "Failed to receive response\n");
        close(nm_socket);
        return -1;
    }
    
    if (header.command_code == RESP_OK) {
        printf("\n%s\n\n", response ? response : "");
    } else {
        printf("Error: %s\n", response ? response : "INFO failed");
    }
    
    if (response) free(response);
    close(nm_socket);
    return 0;
}

int execute_view(const char *option) {
    log_message(LOG_INFO, "VIEW command: option=%s", option ? option : "");
    
    int nm_socket = socket(AF_INET, SOCK_STREAM, 0);
    if (nm_socket < 0) {
        fprintf(stderr, "Failed to create socket\n");
        return -1;
    }
    
    struct sockaddr_in nm_addr;
    nm_addr.sin_family = AF_INET;
    nm_addr.sin_port = htons(g_client_state.nm_port);
    inet_pton(AF_INET, g_client_state.nm_ip, &nm_addr.sin_addr);
    
    if (connect(nm_socket, (struct sockaddr *)&nm_addr, sizeof(nm_addr)) < 0) {
        fprintf(stderr, "Failed to connect to Name Server\n");
        close(nm_socket);
        return -1;
    }
    
    char payload[512];
    if (option) {
        // Pass option as-is (-l, -a, -al, -la, etc.)
        snprintf(payload, sizeof(payload), "%s|%s|", g_client_state.username, option);
    } else {
        // No option means just list accessible files
        snprintf(payload, sizeof(payload), "%s||", g_client_state.username);
    }
    
    if (send_message(nm_socket, REQ_VIEW, payload) < 0) {
        fprintf(stderr, "Failed to send VIEW\n");
        close(nm_socket);
        return -1;
    }
    
    MessageHeader header;
    char *response = NULL;
    if (recv_message(nm_socket, &header, &response) < 0) {
        fprintf(stderr, "Failed to receive response\n");
        close(nm_socket);
        return -1;
    }
    
    if (header.command_code == RESP_OK) {
        printf("\n%s\n\n", response ? response : "");
    } else {
        printf("Error: %s\n", response ? response : "VIEW failed");
    }
    
    if (response) free(response);
    close(nm_socket);
    return 0;
}

int execute_list(void) {
    log_message(LOG_INFO, "LIST command");
    
    int nm_socket = socket(AF_INET, SOCK_STREAM, 0);
    if (nm_socket < 0) {
        fprintf(stderr, "Failed to create socket\n");
        return -1;
    }
    
    struct sockaddr_in nm_addr;
    nm_addr.sin_family = AF_INET;
    nm_addr.sin_port = htons(g_client_state.nm_port);
    inet_pton(AF_INET, g_client_state.nm_ip, &nm_addr.sin_addr);
    
    if (connect(nm_socket, (struct sockaddr *)&nm_addr, sizeof(nm_addr)) < 0) {
        fprintf(stderr, "Failed to connect to Name Server\n");
        close(nm_socket);
        return -1;
    }
    
    if (send_message(nm_socket, REQ_LIST_USERS, "") < 0) {
        fprintf(stderr, "Failed to send LIST\n");
        close(nm_socket);
        return -1;
    }
    
    MessageHeader header;
    char *response = NULL;
    if (recv_message(nm_socket, &header, &response) < 0) {
        fprintf(stderr, "Failed to receive response\n");
        close(nm_socket);
        return -1;
    }
    
    if (header.command_code == RESP_OK) {
        printf("\n%s\n\n", response ? response : "");
    } else {
        printf("Error: %s\n", response ? response : "LIST failed");
    }
    
    if (response) free(response);
    close(nm_socket);
    return 0;
}

int execute_addaccess(const char *perm, const char *filename, const char *username) {
    log_message(LOG_INFO, "ADDACCESS command: perm=%s, file=%s, user=%s", perm, filename, username);
    
    int nm_socket = socket(AF_INET, SOCK_STREAM, 0);
    if (nm_socket < 0) {
        fprintf(stderr, "Failed to create socket\n");
        return -1;
    }
    
    struct sockaddr_in nm_addr;
    nm_addr.sin_family = AF_INET;
    nm_addr.sin_port = htons(g_client_state.nm_port);
    inet_pton(AF_INET, g_client_state.nm_ip, &nm_addr.sin_addr);
    
    if (connect(nm_socket, (struct sockaddr *)&nm_addr, sizeof(nm_addr)) < 0) {
        fprintf(stderr, "Failed to connect to Name Server\n");
        close(nm_socket);
        return -1;
    }
    
    char payload[512];
    snprintf(payload, sizeof(payload), "%s|%s|%s|%s|", perm, filename, username, g_client_state.username);
    
    if (send_message(nm_socket, REQ_ADDACCESS, payload) < 0) {
        fprintf(stderr, "Failed to send ADDACCESS\n");
        close(nm_socket);
        return -1;
    }
    
    MessageHeader header;
    char *response = NULL;
    if (recv_message(nm_socket, &header, &response) < 0) {
        fprintf(stderr, "Failed to receive response\n");
        close(nm_socket);
        return -1;
    }
    
    if (header.command_code == RESP_OK) {
        printf("Access granted: %s now has %s access to %s\n", username, 
               (strcmp(perm, "W") == 0) ? "write" : "read", filename);
        log_message(LOG_INFO, "ADDACCESS completed");
    } else {
        printf("Error: %s\n", response ? response : "ADDACCESS failed");
    }
    
    if (response) free(response);
    close(nm_socket);
    return 0;
}

int execute_remaccess(const char *filename, const char *username) {
    log_message(LOG_INFO, "REMACCESS command: file=%s, user=%s", filename, username);
    
    int nm_socket = socket(AF_INET, SOCK_STREAM, 0);
    if (nm_socket < 0) {
        fprintf(stderr, "Failed to create socket\n");
        return -1;
    }
    
    struct sockaddr_in nm_addr;
    nm_addr.sin_family = AF_INET;
    nm_addr.sin_port = htons(g_client_state.nm_port);
    inet_pton(AF_INET, g_client_state.nm_ip, &nm_addr.sin_addr);
    
    if (connect(nm_socket, (struct sockaddr *)&nm_addr, sizeof(nm_addr)) < 0) {
        fprintf(stderr, "Failed to connect to Name Server\n");
        close(nm_socket);
        return -1;
    }
    
    char payload[512];
    snprintf(payload, sizeof(payload), "%s|%s|%s|", filename, username, g_client_state.username);
    
    if (send_message(nm_socket, REQ_REMACCESS, payload) < 0) {
        fprintf(stderr, "Failed to send REMACCESS\n");
        close(nm_socket);
        return -1;
    }
    
    MessageHeader header;
    char *response = NULL;
    if (recv_message(nm_socket, &header, &response) < 0) {
        fprintf(stderr, "Failed to receive response\n");
        close(nm_socket);
        return -1;
    }
    
    if (header.command_code == RESP_OK) {
        printf("Access revoked: %s no longer has access to %s\n", username, filename);
        log_message(LOG_INFO, "REMACCESS completed");
    } else {
        printf("Error: %s\n", response ? response : "REMACCESS failed");
    }
    
    if (response) free(response);
    close(nm_socket);
    return 0;
}

int execute_stream(const char *filename) {
    log_message(LOG_INFO, "STREAM command: %s", filename);
    
    // Connect to NM to get SS location
    int nm_socket = socket(AF_INET, SOCK_STREAM, 0);
    if (nm_socket < 0) {
        fprintf(stderr, "Failed to create socket\n");
        return -1;
    }
    
    struct sockaddr_in nm_addr;
    nm_addr.sin_family = AF_INET;
    nm_addr.sin_port = htons(g_client_state.nm_port);
    inet_pton(AF_INET, g_client_state.nm_ip, &nm_addr.sin_addr);
    
    if (connect(nm_socket, (struct sockaddr *)&nm_addr, sizeof(nm_addr)) < 0) {
        fprintf(stderr, "Failed to connect to Name Server\n");
        close(nm_socket);
        return -1;
    }
    
    char payload[512];
    snprintf(payload, sizeof(payload), "%s|%s|", filename, g_client_state.username);
    
    if (send_message(nm_socket, REQ_STREAM, payload) < 0) {
        fprintf(stderr, "Failed to send STREAM request\n");
        close(nm_socket);
        return -1;
    }
    
    MessageHeader header;
    char *response = NULL;
    if (recv_message(nm_socket, &header, &response) < 0) {
        fprintf(stderr, "Failed to receive SS location\n");
        close(nm_socket);
        return -1;
    }
    
    close(nm_socket);
    
    if (header.command_code != RESP_OK) {
        printf("Error: %s\n", response ? response : "File not found");
        if (response) free(response);
        return -1;
    }
    
    // Parse SS location from response
    char ss_ip[MAX_IP_LEN];
    int ss_port;
    sscanf(response, "%15[^:]:%d", ss_ip, &ss_port);
    
    if (response) free(response);
    
    // Connect to SS for streaming
    int ss_socket = socket(AF_INET, SOCK_STREAM, 0);
    if (ss_socket < 0) {
        fprintf(stderr, "Failed to create socket for SS\n");
        return -1;
    }
    
    struct sockaddr_in ss_addr;
    ss_addr.sin_family = AF_INET;
    ss_addr.sin_port = htons(ss_port);
    inet_pton(AF_INET, ss_ip, &ss_addr.sin_addr);
    
    if (connect(ss_socket, (struct sockaddr *)&ss_addr, sizeof(ss_addr)) < 0) {
        fprintf(stderr, "Failed to connect to Storage Server\n");
        close(ss_socket);
        return -1;
    }
    
    log_message(LOG_INFO, "Connected to Storage Server for streaming");
    
    snprintf(payload, sizeof(payload), "%s|", filename);
    
    if (send_message(ss_socket, REQ_SS_STREAM, payload) < 0) {
        fprintf(stderr, "Failed to send STREAM to SS\n");
        close(ss_socket);
        return -1;
    }
    
    // Stream the file content word by word, looking for STOP marker
    printf("\n--- Stream Start ---\n");
    fflush(stdout);
    
    char buffer[4096];
    const char *stop_marker = "<<<STOP_STREAM>>>";
    size_t stop_marker_len = strlen(stop_marker);
    
    // Use a sliding window to detect STOP marker without storing entire file
    char tail_buffer[64] = {0};  // Buffer to hold tail of stream for marker detection
    size_t tail_len = 0;
    int n;
    
    while ((n = recv(ss_socket, buffer, sizeof(buffer) - 1, 0)) > 0) {
        buffer[n] = '\0';
        
        // Check if STOP marker is in current buffer
        char *stop_pos = strstr(buffer, stop_marker);
        if (stop_pos) {
            // Found STOP marker - print everything before it
            *stop_pos = '\0';
            printf("%s", buffer);
            fflush(stdout);
            log_message(LOG_INFO, "Received STOP_STREAM marker in buffer, ending stream gracefully");
            break;
        }
        
        // Check if STOP marker spans buffer boundary (tail + current buffer)
        if (tail_len > 0) {
            char combined[128];
            snprintf(combined, sizeof(combined), "%s%s", tail_buffer, buffer);
            stop_pos = strstr(combined, stop_marker);
            if (stop_pos) {
                // Found marker spanning boundary
                size_t before_marker = stop_pos - combined;
                if (before_marker < tail_len) {
                    // Marker starts in tail buffer
                    tail_buffer[before_marker] = '\0';
                    printf("%s", tail_buffer);
                } else {
                    // Print remaining tail and part of buffer
                    printf("%s", tail_buffer);
                    size_t buffer_part = before_marker - tail_len;
                    buffer[buffer_part] = '\0';
                    printf("%s", buffer);
                }
                fflush(stdout);
                log_message(LOG_INFO, "Received STOP_STREAM marker spanning buffers, ending stream gracefully");
                break;
            }
        }
        
        // Print the received data
        printf("%s", buffer);
        fflush(stdout);
        
        // Update tail buffer with end of current buffer
        size_t marker_check_len = (n < (int)stop_marker_len) ? n : stop_marker_len;
        strncpy(tail_buffer, buffer + n - marker_check_len, marker_check_len);
        tail_buffer[marker_check_len] = '\0';
        tail_len = marker_check_len;
    }
    
    // Check if stream ended due to error
    if (n < 0) {
        // recv() error - connection problem (SS likely crashed)
        fprintf(stderr, "\nError: Connection to Storage Server lost during streaming\n");
        log_message(LOG_ERROR, "STREAM interrupted: %s", strerror(errno));
        close(ss_socket);
        return -1;
    }
    
    printf("\n--- Stream End ---\n\n");
    
    log_message(LOG_INFO, "STREAM completed successfully");
    close(ss_socket);
    return 0;
}

int execute_exec(const char *filename) {
    log_message(LOG_INFO, "EXEC command: %s", filename);
    
    // Connect to NM to execute shell command
    int nm_socket = socket(AF_INET, SOCK_STREAM, 0);
    if (nm_socket < 0) {
        fprintf(stderr, "Failed to create socket\n");
        return -1;
    }
    
    struct sockaddr_in nm_addr;
    nm_addr.sin_family = AF_INET;
    nm_addr.sin_port = htons(g_client_state.nm_port);
    inet_pton(AF_INET, g_client_state.nm_ip, &nm_addr.sin_addr);
    
    if (connect(nm_socket, (struct sockaddr *)&nm_addr, sizeof(nm_addr)) < 0) {
        fprintf(stderr, "Failed to connect to Name Server\n");
        close(nm_socket);
        return -1;
    }
    
    char payload[512];
    snprintf(payload, sizeof(payload), "%s|%s|", filename, g_client_state.username);
    
    if (send_message(nm_socket, REQ_EXEC, payload) < 0) {
        fprintf(stderr, "Failed to send EXEC request\n");
        close(nm_socket);
        return -1;
    }
    
    MessageHeader header;
    char *response = NULL;
    if (recv_message(nm_socket, &header, &response) < 0) {
        fprintf(stderr, "Failed to receive response\n");
        close(nm_socket);
        return -1;
    }
    
    close(nm_socket);
    
    if (header.command_code == RESP_OK) {
        printf("\n--- Execution Output ---\n");
        printf("%s", response ? response : "");
        printf("\n--- End Output ---\n\n");
        log_message(LOG_INFO, "EXEC completed");
    } else {
        printf("Error: %s\n", response ? response : "EXEC failed");
    }
    
    if (response) free(response);
    return 0;
}

//BONUS (CHECKPOINT)
int execute_checkpoint(const char *filename, const char *tag) {
    log_message(LOG_INFO, "CHECKPOINT command: %s, tag=%s", filename, tag);
    
    int nm_socket = socket(AF_INET, SOCK_STREAM, 0);
    if (nm_socket < 0) {
        fprintf(stderr, "Failed to create socket\n");
        return -1;
    }
    
    struct sockaddr_in nm_addr;
    nm_addr.sin_family = AF_INET;
    nm_addr.sin_port = htons(g_client_state.nm_port);
    inet_pton(AF_INET, g_client_state.nm_ip, &nm_addr.sin_addr);
    
    if (connect(nm_socket, (struct sockaddr *)&nm_addr, sizeof(nm_addr)) < 0) {
        fprintf(stderr, "Failed to connect to Name Server\n");
        close(nm_socket);
        return -1;
    }
    
    // Build payload: filename|username|tag|
    char payload[512];
    snprintf(payload, sizeof(payload), "%s|%s|%s|", filename, g_client_state.username, tag);
    
    if (send_message(nm_socket, REQ_CHECKPOINT, payload) < 0) {
        fprintf(stderr, "Failed to send CHECKPOINT request\n");
        close(nm_socket);
        return -1;
    }
    
    MessageHeader header;
    char *response = NULL;
    if (recv_message(nm_socket, &header, &response) < 0) {
        fprintf(stderr, "Failed to receive response\n");
        close(nm_socket);
        return -1;
    }
    
    if (header.command_code == RESP_OK) {
        printf("Checkpoint '%s' created successfully for file '%s'!\n", tag, filename);
        log_message(LOG_INFO, "CHECKPOINT completed: %s with tag %s", filename, tag);
    } else {
        printf("Error creating checkpoint: %s\n", response ? response : "Unknown error");
    }
    
    if (response) free(response);
    close(nm_socket);
    return 0;
}

int execute_view_checkpoint(const char *filename, const char *tag) {
    log_message(LOG_INFO, "VIEWCHECKPOINT command: %s, tag=%s", filename, tag);
    
    // Get SS location from NM first
    int nm_socket = socket(AF_INET, SOCK_STREAM, 0);
    if (nm_socket < 0) {
        fprintf(stderr, "Failed to create socket\n");
        return -1;
    }
    
    struct sockaddr_in nm_addr;
    nm_addr.sin_family = AF_INET;
    nm_addr.sin_port = htons(g_client_state.nm_port);
    inet_pton(AF_INET, g_client_state.nm_ip, &nm_addr.sin_addr);
    
    if (connect(nm_socket, (struct sockaddr *)&nm_addr, sizeof(nm_addr)) < 0) {
        fprintf(stderr, "Failed to connect to Name Server\n");
        close(nm_socket);
        return -1;
    }
    
    // Build payload: filename|username|tag|
    char payload[512];
    snprintf(payload, sizeof(payload), "%s|%s|%s|", filename, g_client_state.username, tag);
    
    if (send_message(nm_socket, REQ_VIEW_CHECKPOINT, payload) < 0) {
        fprintf(stderr, "Failed to send VIEWCHECKPOINT request\n");
        close(nm_socket);
        return -1;
    }
    
    MessageHeader header;
    char *response = NULL;
    if (recv_message(nm_socket, &header, &response) < 0) {
        fprintf(stderr, "Failed to receive response\n");
        close(nm_socket);
        return -1;
    }
    
    if (header.command_code != RESP_OK) {
        printf("Error: %s\n", response ? response : "VIEWCHECKPOINT failed");
        if (response) free(response);
        close(nm_socket);
        return -1;
    }
    
    // Parse SS info from response
    char ss_ip[MAX_IP_LEN] = {0};
    int ss_port = 0;
    int offset = 0;
    extract_string_from_payload(response, header.payload_length, ss_ip, &offset);
    char port_str[16] = {0};
    extract_string_from_payload(response, header.payload_length, port_str, &offset);
    ss_port = atoi(port_str);
    
    if (response) free(response);
    close(nm_socket);
    
    // Connect directly to Storage Server
    int ss_socket = socket(AF_INET, SOCK_STREAM, 0);
    if (ss_socket < 0) {
        fprintf(stderr, "Failed to create socket for SS\n");
        return -1;
    }
    
    struct sockaddr_in ss_addr;
    ss_addr.sin_family = AF_INET;
    ss_addr.sin_port = htons(ss_port);
    inet_pton(AF_INET, ss_ip, &ss_addr.sin_addr);
    
    if (connect(ss_socket, (struct sockaddr *)&ss_addr, sizeof(ss_addr)) < 0) {
        fprintf(stderr, "Failed to connect to Storage Server\n");
        close(ss_socket);
        return -1;
    }
    
    // Send VIEW_CHECKPOINT request to SS
    snprintf(payload, sizeof(payload), "%s|%s|", filename, tag);
    
    if (send_message(ss_socket, REQ_SS_VIEW_CHECKPOINT, payload) < 0) {
        fprintf(stderr, "Failed to send VIEW_CHECKPOINT to SS\n");
        close(ss_socket);
        return -1;
    }
    
    char *checkpoint_content = NULL;
    if (recv_message(ss_socket, &header, &checkpoint_content) < 0) {
        fprintf(stderr, "Failed to receive checkpoint content\n");
        close(ss_socket);
        return -1;
    }
    
    if (header.command_code == RESP_OK) {
        printf("\n--- Checkpoint '%s' Content ---\n", tag);
        if (checkpoint_content && strlen(checkpoint_content) > 0) {
            printf("%s", checkpoint_content);
        } else {
            printf("(Checkpoint is empty)");
        }
        printf("\n--- End of Checkpoint ---\n\n");
        log_message(LOG_INFO, "VIEWCHECKPOINT completed: %s tag %s", filename, tag);
    } else {
        printf("Error viewing checkpoint: %s\n", checkpoint_content ? checkpoint_content : "Unknown error");
    }
    
    if (checkpoint_content) free(checkpoint_content);
    close(ss_socket);
    return 0;
}

int execute_revert(const char *filename, const char *tag) {
    log_message(LOG_INFO, "REVERT command: %s, tag=%s", filename, tag);
    
    int nm_socket = socket(AF_INET, SOCK_STREAM, 0);
    if (nm_socket < 0) {
        fprintf(stderr, "Failed to create socket\n");
        return -1;
    }
    
    struct sockaddr_in nm_addr;
    nm_addr.sin_family = AF_INET;
    nm_addr.sin_port = htons(g_client_state.nm_port);
    inet_pton(AF_INET, g_client_state.nm_ip, &nm_addr.sin_addr);
    
    if (connect(nm_socket, (struct sockaddr *)&nm_addr, sizeof(nm_addr)) < 0) {
        fprintf(stderr, "Failed to connect to Name Server\n");
        close(nm_socket);
        return -1;
    }
    
    // Build payload: filename|username|tag|
    char payload[512];
    snprintf(payload, sizeof(payload), "%s|%s|%s|", filename, g_client_state.username, tag);
    
    if (send_message(nm_socket, REQ_REVERT, payload) < 0) {
        fprintf(stderr, "Failed to send REVERT request\n");
        close(nm_socket);
        return -1;
    }
    
    MessageHeader header;
    char *response = NULL;
    if (recv_message(nm_socket, &header, &response) < 0) {
        fprintf(stderr, "Failed to receive response\n");
        close(nm_socket);
        return -1;
    }
    
    if (header.command_code == RESP_OK) {
        printf("File '%s' successfully reverted to checkpoint '%s'!\n", filename, tag);
        log_message(LOG_INFO, "REVERT completed: %s to tag %s", filename, tag);
    } else {
        printf("Error reverting file: %s\n", response ? response : "Unknown error");
    }
    
    if (response) free(response);
    close(nm_socket);
    return 0;
}

int execute_list_checkpoints(const char *filename) {
    log_message(LOG_INFO, "LISTCHECKPOINTS command: %s", filename);
    
    // Get SS location from NM first
    int nm_socket = socket(AF_INET, SOCK_STREAM, 0);
    if (nm_socket < 0) {
        fprintf(stderr, "Failed to create socket\n");
        return -1;
    }
    
    struct sockaddr_in nm_addr;
    nm_addr.sin_family = AF_INET;
    nm_addr.sin_port = htons(g_client_state.nm_port);
    inet_pton(AF_INET, g_client_state.nm_ip, &nm_addr.sin_addr);
    
    if (connect(nm_socket, (struct sockaddr *)&nm_addr, sizeof(nm_addr)) < 0) {
        fprintf(stderr, "Failed to connect to Name Server\n");
        close(nm_socket);
        return -1;
    }
    
    // Build payload: filename|username|
    char payload[512];
    snprintf(payload, sizeof(payload), "%s|%s|", filename, g_client_state.username);
    
    if (send_message(nm_socket, REQ_LIST_CHECKPOINTS, payload) < 0) {
        fprintf(stderr, "Failed to send LISTCHECKPOINTS request\n");
        close(nm_socket);
        return -1;
    }
    
    MessageHeader header;
    char *response = NULL;
    if (recv_message(nm_socket, &header, &response) < 0) {
        fprintf(stderr, "Failed to receive response\n");
        close(nm_socket);
        return -1;
    }
    
    if (header.command_code != RESP_OK) {
        printf("Error: %s\n", response ? response : "LISTCHECKPOINTS failed");
        if (response) free(response);
        close(nm_socket);
        return -1;
    }
    
    // Parse SS info from response
    char ss_ip[MAX_IP_LEN] = {0};
    int ss_port = 0;
    int offset = 0;
    extract_string_from_payload(response, header.payload_length, ss_ip, &offset);
    char port_str[16] = {0};
    extract_string_from_payload(response, header.payload_length, port_str, &offset);
    ss_port = atoi(port_str);
    
    if (response) free(response);
    close(nm_socket);
    
    // Connect directly to Storage Server
    int ss_socket = socket(AF_INET, SOCK_STREAM, 0);
    if (ss_socket < 0) {
        fprintf(stderr, "Failed to create socket for SS\n");
        return -1;
    }
    
    struct sockaddr_in ss_addr;
    ss_addr.sin_family = AF_INET;
    ss_addr.sin_port = htons(ss_port);
    inet_pton(AF_INET, ss_ip, &ss_addr.sin_addr);
    
    if (connect(ss_socket, (struct sockaddr *)&ss_addr, sizeof(ss_addr)) < 0) {
        fprintf(stderr, "Failed to connect to Storage Server\n");
        close(ss_socket);
        return -1;
    }
    
    // Send LIST_CHECKPOINTS request to SS
    snprintf(payload, sizeof(payload), "%s|", filename);
    
    if (send_message(ss_socket, REQ_SS_LIST_CHECKPOINTS, payload) < 0) {
        fprintf(stderr, "Failed to send LIST_CHECKPOINTS to SS\n");
        close(ss_socket);
        return -1;
    }
    
    char *checkpoint_list = NULL;
    if (recv_message(ss_socket, &header, &checkpoint_list) < 0) {
        fprintf(stderr, "Failed to receive checkpoint list\n");
        close(ss_socket);
        return -1;
    }
    
    if (header.command_code == RESP_OK) {
        printf("\n--- Checkpoints for '%s' ---\n", filename);
        if (checkpoint_list && strlen(checkpoint_list) > 0) {
            printf("%s", checkpoint_list);
        } else {
            printf("No checkpoints available");
        }
        printf("\n--- End of Checkpoints ---\n\n");
        log_message(LOG_INFO, "LISTCHECKPOINTS completed: %s", filename);
    } else {
        printf("Error listing checkpoints: %s\n", checkpoint_list ? checkpoint_list : "Unknown error");
    }
    
    if (checkpoint_list) free(checkpoint_list);
    close(ss_socket);
    return 0;
}

/* ============================================================================
   CLIENT MAIN
   ============================================================================ */

int main(int argc, char *argv[]) {


    // Register the handler
    signal(SIGSEGV, signal_handler);
    signal(SIGABRT, signal_handler);
    // Parse arguments
    if (argc < 3) {
        fprintf(stderr, "Usage: %s <nm_ip> <nm_port>\n", argv[0]);
        fprintf(stderr, "Example: %s localhost 9999\n", argv[0]);
        exit(EXIT_FAILURE);
    }
    
    const char *nm_ip = argv[1];
    int nm_port = atoi(argv[2]);
    
    // Initialize logging
    init_logging("client.log");
    
    log_message(LOG_INFO, "Client starting");
    log_message(LOG_INFO, "Name Server Address: %s:%d", nm_ip, nm_port);
    
    // Get username from user
    printf("Enter username: ");
    fflush(stdout);
    
    char username[MAX_USERNAME_LEN];
    if (fgets(username, sizeof(username), stdin) == NULL) {
        fprintf(stderr, "Failed to read username\n");
        exit(EXIT_FAILURE);
    }
    
    // Remove trailing newline
    if (username[strlen(username) - 1] == '\n') {
        username[strlen(username) - 1] = '\0';
    }
    
    // Trim leading and trailing whitespace
    int start = 0, end = strlen(username) - 1;
    while (start < (int)strlen(username) && (username[start] == ' ' || username[start] == '\t')) {
        start++;
    }
    while (end >= 0 && (username[end] == ' ' || username[end] == '\t')) {
        end--;
    }
    if (end >= start) {
        username[end + 1] = '\0';
        memmove(username, username + start, strlen(username + start) + 1);
    } else {
        username[0] = '\0';
    }
    
    // Validate username is not empty
    if (strlen(username) == 0) {
        fprintf(stderr, "Error: Username cannot be empty\n");
        fprintf(stderr, "Please restart the client and provide a valid username\n");
        exit(EXIT_FAILURE);
    }
    
    // Validate username length
    if (strlen(username) >= MAX_USERNAME_LEN) {
        fprintf(stderr, "Error: Username too long (max %d characters)\n", MAX_USERNAME_LEN - 1);
        exit(EXIT_FAILURE);
    }
    
    // Validate no invalid characters (delimiter and path separators)
    if (strchr(username, '|') != NULL) {
        fprintf(stderr, "Error: Username cannot contain '|' character\n");
        exit(EXIT_FAILURE);
    }
    if (strchr(username, '/') != NULL || strchr(username, '\\') != NULL) {
        fprintf(stderr, "Error: Username cannot contain path separators ('/' or '\\')\n");
        exit(EXIT_FAILURE);
    }
    if (strchr(username, '\n') != NULL || strchr(username, '\r') != NULL) {
        fprintf(stderr, "Error: Username cannot contain newline characters\n");
        exit(EXIT_FAILURE);
    }
    
    // Validate no control characters
    for (size_t i = 0; i < strlen(username); i++) {
        if (username[i] < 32 || username[i] == 127) {
            fprintf(stderr, "Error: Username cannot contain control characters\n");
            exit(EXIT_FAILURE);
        }
    }
    
    log_message(LOG_INFO, "Username validated: %s", username);
    
    // Initialize client state
    strncpy(g_client_state.username, username, MAX_USERNAME_LEN - 1);
    strncpy(g_client_state.nm_ip, nm_ip, MAX_IP_LEN - 1);
    g_client_state.nm_port = nm_port;
    
    // Register with NM
    if (register_with_nm() != 0) {
        fprintf(stderr, "Failed to register with Name Server\n");
        exit(EXIT_FAILURE);
    }
    
    // Main REPL loop
    printf("\nEnter commands (type 'EXIT' to quit):\n");
    printf("Available commands: VIEW, READ, CREATE, WRITE, DELETE, UNDO, INFO, STREAM, LIST, ADDACCESS, REMACCESS, EXEC\n\n");
    
    char command_line[1024];
    while (1) {
        printf("> ");
        fflush(stdout);
        
        if (fgets(command_line, sizeof(command_line), stdin) == NULL) {
            break;
        }
        
        int result = parse_and_execute_command(command_line);
        if (result < 0) {
            break;
        }
    }
    
    log_message(LOG_INFO, "Client exiting");
    close_logging();
    
    printf("Goodbye!\n");
    
    return 0;
}

//-------------------------LLM CODE ENDS---------------------------------------------------