//-------------------------------------LLM CODE BEGINS-----------------------------------------------------
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <arpa/inet.h>
#include <pthread.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <dirent.h>
#include <errno.h>
#include <ctype.h>
#include <time.h>
#include "storageserver.h"
#include "utils.h"

/* ============================================================================
   GLOBAL DATA STRUCTURES
   ============================================================================ */

pthread_mutex_t g_sentence_locks_mutex = PTHREAD_MUTEX_INITIALIZER;
pthread_mutex_t g_file_io_mutex = PTHREAD_MUTEX_INITIALIZER;
pthread_mutex_t g_write_sessions_mutex = PTHREAD_MUTEX_INITIALIZER;
pthread_mutex_t g_checkpoints_mutex = PTHREAD_MUTEX_INITIALIZER;

// Checkpoint data structure
typedef struct {
    char filename[MAX_FILENAME_LEN];
    char tag[64];
    char created_by[MAX_USERNAME_LEN];
    time_t timestamp;
    char checkpoint_path[512];
} CheckpointInfo;

CheckpointInfo *g_checkpoints = NULL;
int g_checkpoint_count = 0;

SentenceLock *g_active_locks = NULL;
int g_active_locks_count = 0;

// Write session tracking
typedef struct {
    char filename[MAX_FILENAME_LEN];
    int sentence_index;
    char session_token[256];
    char *current_sentence_buffer;  // Working copy of the sentence
    int socket_fd;  // Track which connection owns this session
} WriteSession;

WriteSession *g_write_sessions = NULL;
int g_write_sessions_count = 0;

SSConfig g_ss_config;

typedef struct {
    int word_index;
    char text[1024];
} WordOp;

// Forward declarations
void cleanup_connection_locks(int socket_fd);

//helper function
// Helper function to build sentence from word operations
// CRITICAL: Client sends indices relative to the CURRENT modified state
// Each operation applies to the sentence as it exists after all previous operations
// NO cumulative adjustment needed - client handles this!
char *build_sentence_from_operations(char *original_sentence, WordOp *operations, int op_count) {
    // Strip sentence delimiters from the end before processing
    char sentence_delimiter = '\0';
    char temp_sentence[MAX_SENTENCE_LEN];
    strcpy(temp_sentence, original_sentence);
    
    int len = strlen(temp_sentence);
    if (len > 0) {
        if (temp_sentence[len - 1] == '.' || temp_sentence[len - 1] == '!' || temp_sentence[len - 1] == '?') {
            sentence_delimiter = temp_sentence[len - 1];
            temp_sentence[len - 1] = '\0';  // Remove the delimiter
        }
    }
    
    // Start with the processed sentence (without delimiter)
    char *current_sentence = (char *)malloc(MAX_SENTENCE_LEN);
    strcpy(current_sentence, temp_sentence);
    
    // Process operations sequentially, applying each to the current state
    // Client already provides indices relative to the modified sentence!
    for (int op_idx = 0; op_idx < op_count; op_idx++) {
        // Use the index directly from client - they've already adjusted for previous ops
        int insert_pos = operations[op_idx].word_index;
        char *new_content = operations[op_idx].text;
        
        // Parse current sentence into words
        char **words = (char **)malloc(1024 * sizeof(char *));
        int word_count = 0;
        
        if (current_sentence && strlen(current_sentence) > 0) {
            char *sentence_copy = (char *)malloc(strlen(current_sentence) + 1);
            strcpy(sentence_copy, current_sentence);
            
            char *token = strtok(sentence_copy, " ");
            while (token && word_count < 1024) {
                words[word_count] = (char *)malloc(strlen(token) + 1);
                strcpy(words[word_count], token);
                word_count++;
                token = strtok(NULL, " ");
            }
            free(sentence_copy);
        }
        
        // Parse the new content into words
        char **new_words = (char **)malloc(1024 * sizeof(char *));
        int new_word_count = 0;
        
        char *content_copy = (char *)malloc(strlen(new_content) + 1);
        strcpy(content_copy, new_content);
        
        char *token = strtok(content_copy, " ");
        while (token && new_word_count < 1024) {
            new_words[new_word_count] = (char *)malloc(strlen(token) + 1);
            strcpy(new_words[new_word_count], token);
            new_word_count++;
            token = strtok(NULL, " ");
        }
        free(content_copy);
        
        // Boundary check: clamp to valid range [0, word_count]
        if (insert_pos < 0) insert_pos = 0;
        if (insert_pos > word_count) insert_pos = word_count;
        
        // Build new sentence with insertion
        char *new_sentence = (char *)malloc(MAX_SENTENCE_LEN);
        new_sentence[0] = '\0';
        
        // Add words before insertion point
        for (int i = 0; i < insert_pos; i++) {
            if (i > 0) strcat(new_sentence, " ");
            strcat(new_sentence, words[i]);
        }
        
        // Add new words
        for (int i = 0; i < new_word_count; i++) {
            if (insert_pos > 0 || i > 0) strcat(new_sentence, " ");
            strcat(new_sentence, new_words[i]);
        }
        
        // Add words after insertion point
        for (int i = insert_pos; i < word_count; i++) {
            if (insert_pos > 0 || new_word_count > 0 || i > 0) strcat(new_sentence, " ");
            strcat(new_sentence, words[i]);
        }
        
        // Free old arrays
        for (int i = 0; i < word_count; i++) {
            free(words[i]);
        }
        free(words);
        
        for (int i = 0; i < new_word_count; i++) {
            free(new_words[i]);
        }
        free(new_words);
        
        // Update current_sentence for next iteration
        free(current_sentence);
        current_sentence = new_sentence;
    }
    
    // Add back the sentence delimiter if there was one
    if (sentence_delimiter != '\0') {
        char *result = (char *)malloc(MAX_SENTENCE_LEN);
        snprintf(result, MAX_SENTENCE_LEN, "%s%c", current_sentence, sentence_delimiter);
        free(current_sentence);
        return result;
    }
    
    return current_sentence;
}

/* ============================================================================
   STORAGE SERVER MAIN
   ============================================================================ */

int main(int argc, char *argv[]) {
    // Parse command line arguments
    if (argc < 5) {
        fprintf(stderr, "Usage: %s <ss_id> <nm_ip> <nm_port> <ss_client_port> [storage_dir]\n", 
                argv[0]);
        fprintf(stderr, "Example: %s ss1 localhost 9999 8000 ./ss1_storage\n", argv[0]);
        exit(EXIT_FAILURE);
    }
    
    const char *ss_id = argv[1];
    const char *nm_ip = argv[2];
    int nm_port = atoi(argv[3]);
    int client_port = atoi(argv[4]);
    const char *storage_dir = argc > 5 ? argv[5] : "./ss1_storage";
    
    // Initialize logging
    char log_filename[256];
    snprintf(log_filename, sizeof(log_filename), "storage_%s.log", ss_id);
    init_logging(log_filename);
    
    log_message(LOG_INFO, "Storage Server %s starting", ss_id);
    log_message(LOG_INFO, "NM Address: %s:%d", nm_ip, nm_port);
    log_message(LOG_INFO, "Client Port: %d", client_port);
    log_message(LOG_INFO, "Storage Directory: %s", storage_dir);
    
    // Initialize config
    strcpy(g_ss_config.nm_ip, nm_ip);
    g_ss_config.nm_port = nm_port;
    g_ss_config.client_port = client_port;
    strcpy(g_ss_config.storage_directory, storage_dir);
    
    // Get local IP from command line argument (argv[6])
    if (argc > 6) {
        strcpy(g_ss_config.ip, argv[6]); 
    } else {
        printf("WARNING: No IP provided, defaulting to 127.0.0.1\n");
        strcpy(g_ss_config.ip, "127.0.0.1");
    }
    
    // Ensure storage directory exists
    DIR *dir = opendir(storage_dir);
    if (!dir) {
        log_message(LOG_INFO, "Creating storage directory: %s", storage_dir);
        mkdir(storage_dir, 0755);
    } else {
        closedir(dir);
    }
    
    // Register with Name Server
    log_message(LOG_INFO, "Registering with Name Server");
    
    // Scan storage directory for existing files
    char file_list[1024] = {0};
    dir = opendir(storage_dir);
    if (dir) {
        struct dirent *entry;
        int first = 1;
        while ((entry = readdir(dir)) != NULL) {
            // Skip directories (. and ..) and only include regular files
            if (strcmp(entry->d_name, ".") != 0 && strcmp(entry->d_name, "..") != 0) {
                // Check if it's a regular file by trying to construct path and stat it
                char filepath[512];
                snprintf(filepath, sizeof(filepath), "%s/%s", storage_dir, entry->d_name);
                struct stat st;
                if (stat(filepath, &st) == 0 && S_ISREG(st.st_mode)) {
                    if (!first) strcat(file_list, ",");
                    strcat(file_list, entry->d_name);
                    first = 0;
                }
            }
        }
        closedir(dir);
    }
    
    if (strlen(file_list) > 0) {
        log_message(LOG_INFO, "Found existing files: %s", file_list);
    } else {
        log_message(LOG_INFO, "Storage directory is empty");
    }
    
    // Connect to NM and send registration
    int nm_socket = socket(AF_INET, SOCK_STREAM, 0);
    if (nm_socket < 0) {
        log_message(LOG_ERROR, "Failed to create socket for NM connection");
        exit(EXIT_FAILURE);
    }
    
    struct sockaddr_in nm_addr;
    nm_addr.sin_family = AF_INET;
    nm_addr.sin_port = htons(nm_port);
    
    if (inet_pton(AF_INET, nm_ip, &nm_addr.sin_addr) <= 0) {
        log_message(LOG_ERROR, "Invalid NM IP address: %s", nm_ip);
        exit(EXIT_FAILURE);
    }
    
    if (connect(nm_socket, (struct sockaddr *)&nm_addr, sizeof(nm_addr)) < 0) {
        log_message(LOG_ERROR, "Failed to connect to Name Server at %s:%d", nm_ip, nm_port);
        exit(EXIT_FAILURE);
    }
    
    log_message(LOG_INFO, "Connected to Name Server");
    
    // Build registration payload: ip|nm_port|client_port|files
    char reg_payload[2048];
    snprintf(reg_payload, sizeof(reg_payload), "%s|%d|%d|%s|",
             g_ss_config.ip, g_ss_config.nm_port, g_ss_config.client_port, file_list);
    
    if (send_message(nm_socket, REQ_REGISTER_SS, reg_payload) < 0) {
        log_message(LOG_ERROR, "Failed to send registration to NM");
        exit(EXIT_FAILURE);
    }
    
    // Wait for response
    MessageHeader header;
    char *response = NULL;
    if (recv_message(nm_socket, &header, &response) < 0) {
        log_message(LOG_ERROR, "Failed to receive registration response from NM");
        exit(EXIT_FAILURE);
    }
    
    if (header.command_code == RESP_OK) {
        log_message(LOG_INFO, "Successfully registered with Name Server");
    } else {
        log_message(LOG_ERROR, "Name Server rejected registration: %s", response);
        exit(EXIT_FAILURE);
    }
    
    if (response) free(response);
    close(nm_socket);
    
    log_message(LOG_INFO, "Registration complete");
    
    // Now start the client-facing server
    log_message(LOG_INFO, "Starting client server on port %d", client_port);
    
    int server_socket = socket(AF_INET, SOCK_STREAM, 0);
    if (server_socket < 0) {
        log_message(LOG_ERROR, "Failed to create server socket");
        exit(EXIT_FAILURE);
    }
    
    int opt = 1;
    if (setsockopt(server_socket, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt)) < 0) {
        log_message(LOG_ERROR, "setsockopt failed");
        exit(EXIT_FAILURE);
    }
    
    struct sockaddr_in server_addr;
    server_addr.sin_family = AF_INET;
    server_addr.sin_addr.s_addr = INADDR_ANY;
    server_addr.sin_port = htons(client_port);
    
    if (bind(server_socket, (struct sockaddr *)&server_addr, sizeof(server_addr)) < 0) {
        log_message(LOG_ERROR, "Failed to bind server socket");
        exit(EXIT_FAILURE);
    }
    
    if (listen(server_socket, 20) < 0) {
        log_message(LOG_ERROR, "Failed to listen on server socket");
        exit(EXIT_FAILURE);
    }
    
    log_message(LOG_INFO, "Storage Server listening on port %d", client_port);
    
    // Accept loop
    while (1) {
        struct sockaddr_in client_addr;
        socklen_t client_addr_len = sizeof(client_addr);
        
        int client_socket = accept(server_socket, 
                                   (struct sockaddr *)&client_addr, 
                                   &client_addr_len);
        
        if (client_socket < 0) {
            log_message(LOG_WARN, "Failed to accept connection");
            continue;
        }
        
        char client_ip[INET_ADDRSTRLEN];
        inet_ntop(AF_INET, &client_addr.sin_addr, client_ip, INET_ADDRSTRLEN);
        int client_port_actual = ntohs(client_addr.sin_port);
        
        log_message(LOG_INFO, "New client connection from %s:%d", client_ip, client_port_actual);
        
        // Create thread to handle this connection
        int *client_socket_ptr = (int *)malloc(sizeof(int));
        *client_socket_ptr = client_socket;
        
        pthread_t thread_id;
        if (pthread_create(&thread_id, NULL, handle_ss_connection, client_socket_ptr) != 0) {
            log_message(LOG_ERROR, "Failed to create thread for client connection");
            close(client_socket);
            free(client_socket_ptr);
        } else {
            pthread_detach(thread_id);
        }
    }
    
    close(server_socket);
    close_logging();
    
    return 0;
}

/* ============================================================================
   CONNECTION HANDLER
   ============================================================================ */

void *handle_ss_connection(void *arg) {
    int client_socket = *(int *)arg;
    free(arg);
    
    struct sockaddr_in peer_addr;
    socklen_t peer_addr_len = sizeof(peer_addr);
    
    if (getpeername(client_socket, (struct sockaddr *)&peer_addr, &peer_addr_len) < 0) {
        close(client_socket);
        return NULL;
    }
    
    char peer_ip[INET_ADDRSTRLEN];
    inet_ntop(AF_INET, &peer_addr.sin_addr, peer_ip, INET_ADDRSTRLEN);
    int peer_port = ntohs(peer_addr.sin_port);
    
    printf("STORAGE_DEBUG: New connection from %s:%d, socket=%d\n", peer_ip, peer_port, client_socket); fflush(stdout);  // ADD THIS
    int last_cmd=-1;
    while(1){
        // Receive message
        MessageHeader header;
        char *payload = NULL;
        
        if (recv_message(client_socket, &header, &payload) != 0) {
            log_message(LOG_WARN, "Failed to receive message from %s:%d - client disconnected", peer_ip, peer_port);
            printf("STORAGE_DEBUG: Client disconnected, cleaning up socket %d\n", client_socket); fflush(stdout);
            
            // Cleanup any orphaned locks/sessions before closing
            cleanup_connection_locks(client_socket);
            
            close(client_socket);
            if (payload) free(payload);
            return NULL;
        }
        
        log_request("StorageServer", peer_ip, peer_port, "N/A", header.command_code, 
                    payload ? payload : "");
    
        // Handle request based on command code
        switch (header.command_code) {
            case REQ_SS_CREATE:
                handle_ss_create(payload, header.payload_length, client_socket);
                break;
            
            case REQ_SS_READ:
                handle_ss_read(payload, header.payload_length, client_socket);
                break;
            
            case REQ_SS_WRITE_LOCK:
                handle_ss_write_lock(payload, header.payload_length, client_socket);
                break;
            
            case REQ_SS_UPDATE_WORD:
                handle_ss_update_word(payload, header.payload_length, client_socket);
                break;
            
            case REQ_SS_ETIRW:
                handle_ss_etirw(payload, header.payload_length, client_socket);
                break;
            
            case REQ_SS_STREAM:
                handle_ss_stream(payload, header.payload_length, client_socket);
                break;
            
            case REQ_SS_UNDO:
                handle_ss_undo(payload, header.payload_length, client_socket);
                break;
            
            case REQ_SS_DELETE:
                handle_ss_delete(payload, header.payload_length, client_socket);
                break;
            
            case REQ_SS_INFO:
                handle_ss_info(payload, header.payload_length, client_socket);
                break;

            // Add to handle_ss_connection switch statement
            case REQ_SS_CREATE_CHECKPOINT:
                handle_ss_create_checkpoint(payload, header.payload_length, client_socket);
                break;
            case REQ_SS_VIEW_CHECKPOINT:
                handle_ss_view_checkpoint(payload, header.payload_length, client_socket);
                break;
            case REQ_SS_REVERT_CHECKPOINT:
                handle_ss_revert_checkpoint(payload, header.payload_length, client_socket);
                break;
            case REQ_SS_LIST_CHECKPOINTS:
                handle_ss_list_checkpoints(payload, header.payload_length, client_socket);
                break;
            
            default:
                log_message(LOG_WARN, "Unknown command code: %d", header.command_code);
                printf("STORAGE_DEBUG: Unknown command %d, closing socket %d\n", header.command_code, client_socket); fflush(stdout);  // ADD THIS
                send_message(client_socket, RESP_ERR_SERVER_ERROR, "Unknown command");
        }
        last_cmd=header.command_code;
        if (payload) free(payload);
         // For ETIRW command, break after handling since write session is complete
         if (header.command_code == REQ_SS_ETIRW) {
            printf("STORAGE_DEBUG: ETIRW completed, closing socket %d\n", client_socket); fflush(stdout);
            break;
        }
    }


    printf("STORAGE_DEBUG: Closing socket %d after handling command %d\n", client_socket, last_cmd); fflush(stdout);  // ADD THIS
    
    // Cleanup any remaining locks/sessions (shouldn't normally happen for ETIRW, but be safe)
    cleanup_connection_locks(client_socket);
    
    close(client_socket);
    
    return NULL;
}

/* ============================================================================
   REQUEST HANDLERS (STUBS)
   ============================================================================ */

   void handle_ss_read(const char *payload, int payload_len, int socket_fd) {
    // Parse payload: filename|username|
    char filename[MAX_FILENAME_LEN] = {0};
    char username[MAX_USERNAME_LEN] = {0};
    
    int offset = 0;
    extract_string_from_payload(payload, payload_len, filename, &offset);
    extract_string_from_payload(payload, payload_len, username, &offset);
    
    log_message(LOG_INFO, "SS_READ: filename=%s, user=%s", filename, username);
    
    // Validate filename
    if (strchr(filename, '/') || strchr(filename, '\\')) {
        log_message(LOG_ERROR, "Invalid filename (contains path separators): %s", filename);
        send_message(socket_fd, RESP_ERR_INVALID_INDEX, "Invalid filename");
        return;
    }
    
    // Build full filepath
    char filepath[512];
    snprintf(filepath, sizeof(filepath), "%s/%s", g_ss_config.storage_directory, filename);
    
    // Try to open file for reading
    FILE *f = fopen(filepath, "r");
    if (!f) {
        log_message(LOG_WARN, "File not found: %s", filepath);
        send_message(socket_fd, RESP_ERR_FILE_NOT_FOUND, "File not found");
        return;
    }
    
    log_message(LOG_INFO, "Reading file: %s", filepath);
    
    // Get file size
    fseek(f, 0, SEEK_END);
    long file_size = ftell(f);
    fseek(f, 0, SEEK_SET);
    
    if (file_size <= 0) {
        fclose(f);
        log_message(LOG_INFO, "File is empty: %s", filepath);
        send_message(socket_fd, RESP_OK, ""); // Send empty content
        return;
    }
    
    // Read entire file content
    char *file_content = (char *)malloc(file_size + 1);
    if (!file_content) {
        fclose(f);
        log_message(LOG_ERROR, "Memory allocation failed for file content");
        send_message(socket_fd, RESP_ERR_SERVER_ERROR, "Memory allocation failed");
        return;
    }
    
    size_t bytes_read = fread(file_content, 1, file_size, f);
    file_content[bytes_read] = '\0';
    fclose(f);
    
    log_message(LOG_DEBUG, "Read %zu bytes from file: %s", bytes_read, filename);
    
    // Send the file content as the response payload
    if (send_message(socket_fd, RESP_OK, file_content) < 0) {
        log_message(LOG_ERROR, "Failed to send file content response");
    } else {
        log_message(LOG_INFO, "File content sent successfully: %s (%zu bytes)", filename, bytes_read);
    }
    
    free(file_content);
}

void handle_ss_write_lock(const char *payload, int payload_len, int socket_fd) {
    log_message(LOG_DEBUG, "=== WRITE_LOCK HANDLER START ===");
    printf("STORAGE_DEBUG: WRITE_LOCK handler started\n");
    fflush(stdout);
    log_message(LOG_DEBUG, "Received payload: '%.*s' (len=%d)", payload_len, payload, payload_len);
    
    // Parse payload: filename|username|sentence_index|
    char filename[MAX_FILENAME_LEN] = {0};
    char username[MAX_USERNAME_LEN] = {0};
    char sentence_idx_str[16] = {0};
    
    int offset = 0;
    extract_string_from_payload(payload, payload_len, filename, &offset);
    extract_string_from_payload(payload, payload_len, username, &offset);
    extract_string_from_payload(payload, payload_len, sentence_idx_str, &offset);
    
    int sentence_index = atoi(sentence_idx_str);
    
    log_message(LOG_INFO, "WRITE_LOCK request: filename=%s, user=%s, sentence=%d", 
               filename, username, sentence_index);
    log_message(LOG_DEBUG, "Parsed: filename='%s', username='%s', sentence_index=%d", 
               filename, username, sentence_index);

    printf("STORAGE_DEBUG: Parsed request - file=%s, user=%s, sentence=%d\n", filename, username, sentence_index);  // ADD THIS
    fflush(stdout);
    
    // Validate sentence index (must be >= 0)
    if (sentence_index < 0) {
        log_message(LOG_WARN, "Invalid sentence index: %d (must be >= 0)", sentence_index);
        log_message(LOG_DEBUG, "=== WRITE_LOCK HANDLER END (FAILED: invalid index) ===");
        printf("STORAGE_DEBUG: ERROR - Invalid sentence index %d\n", sentence_index);  // ADD THIS
        fflush(stdout);
        send_message(socket_fd, RESP_ERR_INVALID_SENTENCE_INDEX, "ERROR: Sentence index out of range.");
        return;
    }
    log_message(LOG_DEBUG, "Sentence index validation passed");
    printf("STORAGE_DEBUG: Sentence index validation passed\n");  // ADD THIS
    fflush(stdout);
    
    
    // Check if file exists
    if (!file_exists(filename)) {
        log_message(LOG_WARN, "File not found: %s", filename);
        log_message(LOG_DEBUG, "=== WRITE_LOCK HANDLER END (FAILED: file not found) ===");
        printf("STORAGE_DEBUG: ERROR - File not found: %s\n", filename);  // ADD THIS
        fflush(stdout);
        send_message(socket_fd, RESP_ERR_FILE_NOT_FOUND, "File not found");
        return;
    }
    log_message(LOG_DEBUG, "File exists: %s", filename);
    printf("STORAGE_DEBUG: File exists: %s\n", filename);  // ADD THIS
    fflush(stdout);
    
    // Load sentences to validate index
    log_message(LOG_DEBUG, "Loading sentences from file to validate index");
    printf("STORAGE_DEBUG: Loading sentences from file...\n");  // ADD THIS
    fflush(stdout);

    int sentence_count = 0;
    char **sentences = load_file_and_parse_sentences(filename, &sentence_count);
    log_message(LOG_DEBUG, "File contains %d sentences", sentence_count);
    printf("STORAGE_DEBUG: File contains %d sentences\n", sentence_count);  // ADD THIS
    fflush(stdout);
    
    // Allow sentence_index == sentence_count (for appending new sentence)
    if (sentence_index > sentence_count) {
        log_message(LOG_WARN, "Sentence index out of range: %d (total: %d, max allowed: %d)", 
                   sentence_index, sentence_count, sentence_count);
        free_sentences(sentences, sentence_count);
        log_message(LOG_DEBUG, "=== WRITE_LOCK HANDLER END (FAILED: index out of range) ===");
        printf("STORAGE_DEBUG: ERROR - Sentence index %d out of range (max %d)\n", sentence_index, sentence_count);  // ADD THIS
        fflush(stdout);
        send_message(socket_fd, RESP_ERR_INVALID_SENTENCE_INDEX, "ERROR: Sentence index out of range.");
        return;
    }
    log_message(LOG_DEBUG, "Sentence index %d is valid (within range 0-%d)", sentence_index, sentence_count);
    printf("STORAGE_DEBUG: Sentence index %d is valid (range 0-%d)\n", sentence_index, sentence_count);  // ADD THIS
    fflush(stdout);
    
    // CHECK IF PREVIOUS SENTENCE IS COMPLETE (for appending new sentence)
    if (sentence_index == sentence_count && sentence_count > 0) {
        // User is trying to append a new sentence
        // Previous sentence must end with . ! or ?
        char *last_sentence = sentences[sentence_count - 1];
        int last_len = strlen(last_sentence);
        int last_is_complete = 0;
        
        // Find last non-whitespace character
        for (int i = last_len - 1; i >= 0; i--) {
            if (last_sentence[i] == ' ' || last_sentence[i] == '\n' || last_sentence[i] == '\t') {
                continue;
            }
            // Found last non-whitespace character
            if (last_sentence[i] == '.' || last_sentence[i] == '!' || last_sentence[i] == '?') {
                last_is_complete = 1;
            }
            break;
        }
        
        if (!last_is_complete) {
            log_message(LOG_WARN, "Cannot append new sentence: previous sentence incomplete: '%s'", last_sentence);
            free_sentences(sentences, sentence_count);
            log_message(LOG_DEBUG, "=== WRITE_LOCK HANDLER END (FAILED: previous sentence not terminated) ===");
            printf("STORAGE_DEBUG: ERROR - Previous sentence not terminated. Must end with . ! or ?\n");
            fflush(stdout);
            send_message(socket_fd, RESP_ERR_INVALID_SENTENCE_INDEX, "ERROR: Previous sentence not terminated.");
            return;
        }
        log_message(LOG_DEBUG, "Previous sentence is complete, appending allowed");
        printf("STORAGE_DEBUG: Previous sentence is complete, appending allowed\n");
        fflush(stdout);
    }
    
    // Check if sentence is already locked
    log_message(LOG_DEBUG, "Checking if sentence is already locked");
    printf("STORAGE_DEBUG: Checking if sentence is locked...\n");  // ADD THIS
    fflush(stdout);

    if (is_sentence_locked(filename, sentence_index)) {
        const char *lock_owner = get_lock_owner(filename, sentence_index);
        log_message(LOG_WARN, "Sentence already locked: %s[%d] by %s", 
                   filename, sentence_index, lock_owner ? lock_owner : "unknown");
        
        char error_msg[256];
        snprintf(error_msg, sizeof(error_msg), "Sentence locked by %s", 
                lock_owner ? lock_owner : "unknown");
        free_sentences(sentences, sentence_count);
        log_message(LOG_DEBUG, "=== WRITE_LOCK HANDLER END (FAILED: sentence locked) ===");
        printf("STORAGE_DEBUG: ERROR - Sentence already locked by %s\n", lock_owner ? lock_owner : "unknown");  // ADD THIS
        fflush(stdout);
        send_message(socket_fd, RESP_ERR_SENTENCE_LOCKED, error_msg);
        return;
    }
    log_message(LOG_DEBUG, "Sentence is not locked, proceeding");
    printf("STORAGE_DEBUG: Sentence is not locked, proceeding\n");  // ADD THIS
    fflush(stdout);
    
    // Generate session token
    char session_token[256];
    snprintf(session_token, sizeof(session_token), "%ld_%d", time(NULL), rand());
    log_message(LOG_DEBUG, "Generated session token: '%s'", session_token);
    printf("STORAGE_DEBUG: Generated session token: %s\n", session_token);  // ADD THIS
    fflush(stdout);
    
    // Acquire lock
    log_message(LOG_DEBUG, "Attempting to acquire sentence lock");
    printf("STORAGE_DEBUG: Attempting to acquire lock...\n");  // ADD THIS
    fflush(stdout);
    if (acquire_sentence_lock(filename, sentence_index, username, session_token, socket_fd) < 0) {
        log_message(LOG_ERROR, "Failed to acquire lock (internal error)");
        free_sentences(sentences, sentence_count);
        log_message(LOG_DEBUG, "=== WRITE_LOCK HANDLER END (FAILED: lock acquisition) ===");
        printf("STORAGE_DEBUG: ERROR - Failed to acquire lock\n");  // ADD THIS
        fflush(stdout);
        send_message(socket_fd, RESP_ERR_SENTENCE_LOCKED, "Failed to acquire lock");
        return;
    }
    log_message(LOG_DEBUG, "Sentence lock acquired successfully");
    printf("STORAGE_DEBUG: Sentence lock acquired successfully\n");  // ADD THIS
    fflush(stdout);
    
    
    // Create write session with initial sentence buffer
    log_message(LOG_DEBUG, "Creating write session");
    printf("STORAGE_DEBUG: Creating write session...\n");  // ADD THIS
    fflush(stdout);

    pthread_mutex_lock(&g_write_sessions_mutex);
    g_write_sessions = (WriteSession *)realloc(g_write_sessions, 
                                               (g_write_sessions_count + 1) * sizeof(WriteSession));
    
    WriteSession *session = &g_write_sessions[g_write_sessions_count];
    strncpy(session->filename, filename, MAX_FILENAME_LEN - 1);
    session->sentence_index = sentence_index;
    strncpy(session->session_token, session_token, 255);
    session->socket_fd = socket_fd;  // Track socket for cleanup
    
    // Initialize buffer with existing sentence or empty string
    if (sentence_index < sentence_count) {
        log_message(LOG_DEBUG, "Initializing buffer with existing sentence %d", sentence_index);
        log_message(LOG_DEBUG, "Original sentence: '%s'", sentences[sentence_index]);
        session->current_sentence_buffer = (char *)malloc(strlen(sentences[sentence_index]) + 1);
        strcpy(session->current_sentence_buffer, sentences[sentence_index]);
        printf("STORAGE_DEBUG: Initialized buffer with sentence: '%s'\n", sentences[sentence_index]);  // ADD THIS

    } else {
        log_message(LOG_DEBUG, "Initializing buffer with empty string (appending new sentence)");
        // New sentence (appending)
        session->current_sentence_buffer = (char *)malloc(1);
        session->current_sentence_buffer[0] = '\0';
        printf("STORAGE_DEBUG: Initialized empty buffer for new sentence\n");  // ADD THIS

    }
    
    g_write_sessions_count++;
    log_message(LOG_DEBUG, "Write session created (total sessions: %d)", g_write_sessions_count);
    printf("STORAGE_DEBUG: Write session created (total: %d)\n", g_write_sessions_count);  // ADD THIS

    pthread_mutex_unlock(&g_write_sessions_mutex);
    
    free_sentences(sentences, sentence_count);
    
    // Send response with session token
    char response[512];
    snprintf(response, sizeof(response), "%s|", session_token);
    log_message(LOG_DEBUG, "Sending success response with session token");
    printf("STORAGE_DEBUG: Sending success response with token: %s\n", session_token);  // ADD THIS
    fflush(stdout);
    send_message(socket_fd, RESP_OK, response);
    
    log_message(LOG_INFO, "Write lock acquired: %s[%d] for %s (token: %s)", 
               filename, sentence_index, username, session_token);
    log_message(LOG_DEBUG, "=== WRITE_LOCK HANDLER END (SUCCESS) ===");
    printf("STORAGE_DEBUG: WRITE_LOCK completed successfully\n");  // ADD THIS
    fflush(stdout);
}

void handle_ss_update_word(const char *payload, int payload_len, int socket_fd) {
    log_message(LOG_DEBUG, "=== UPDATE_WORD HANDLER START ===");
    log_message(LOG_DEBUG, "Received payload: '%.*s' (len=%d)", payload_len, payload, payload_len);
    
    // Parse payload: filename|sentence_index|word_index|new_content|session_token|
    char filename[MAX_FILENAME_LEN] = {0};
    char sentence_idx_str[16] = {0};
    char word_idx_str[16] = {0};
    char new_content[512] = {0};
    char session_token[256] = {0};
    
    int offset = 0;
    extract_string_from_payload(payload, payload_len, filename, &offset);
    extract_string_from_payload(payload, payload_len, sentence_idx_str, &offset);
    extract_string_from_payload(payload, payload_len, word_idx_str, &offset);
    extract_string_from_payload(payload, payload_len, new_content, &offset);
    extract_string_from_payload(payload, payload_len, session_token, &offset);
    
    int sentence_index = atoi(sentence_idx_str);
    int word_index = atoi(word_idx_str);
    
    log_message(LOG_INFO, "UPDATE_WORD: %s[%d] word[%d] = '%s'", 
               filename, sentence_index, word_index, new_content);
    log_message(LOG_DEBUG, "Parsed: filename='%s', sentence_index=%d, word_index=%d, content='%s', token='%s'",
               filename, sentence_index, word_index, new_content, session_token);
    
    // Find the write session
    log_message(LOG_DEBUG, "Looking for write session");
    pthread_mutex_lock(&g_write_sessions_mutex);
    WriteSession *session = NULL;
    for (int i = 0; i < g_write_sessions_count; i++) {
        if (strcmp(g_write_sessions[i].filename, filename) == 0 &&
            g_write_sessions[i].sentence_index == sentence_index &&
            strcmp(g_write_sessions[i].session_token, session_token) == 0) {
            session = &g_write_sessions[i];
            log_message(LOG_DEBUG, "Found write session at index %d", i);
            break;
        }
    }
    
    if (!session) {
        pthread_mutex_unlock(&g_write_sessions_mutex);
        log_message(LOG_ERROR, "Write session not found or invalid token");
        log_message(LOG_DEBUG, "=== UPDATE_WORD HANDLER END (FAILED: session not found) ===");
        send_message(socket_fd, RESP_ERR_INVALID_SESSION_TOKEN, "Invalid session");
        return;
    }
    
    log_message(LOG_DEBUG, "Current sentence buffer: '%s'", session->current_sentence_buffer);
    
    // Parse words from current sentence buffer
    char *words[1024];
    int word_count = 0;
    
    // Tokenize the current sentence
    char *sentence_copy = (char *)malloc(strlen(session->current_sentence_buffer) + 1);
    strcpy(sentence_copy, session->current_sentence_buffer);
    
    log_message(LOG_DEBUG, "Tokenizing current sentence");
    char *token = strtok(sentence_copy, " ");
    while (token && word_count < 1024) {
        words[word_count] = (char *)malloc(strlen(token) + 1);
        strcpy(words[word_count], token);
        log_message(LOG_DEBUG, "Word[%d] = '%s'", word_count, words[word_count]);
        word_count++;
        token = strtok(NULL, " ");
    }
    free(sentence_copy);
    log_message(LOG_DEBUG, "Current sentence has %d words", word_count);
    
    // Validate word_index (can be from 0 to word_count for insertion)
    if (word_index < 0 || word_index > word_count) {
        log_message(LOG_WARN, "Word index out of range: %d (valid range: 0-%d)", word_index, word_count);
        for (int i = 0; i < word_count; i++) free(words[i]);
        pthread_mutex_unlock(&g_write_sessions_mutex);
        log_message(LOG_DEBUG, "=== UPDATE_WORD HANDLER END (FAILED: index out of range) ===");
        send_message(socket_fd, RESP_ERR_INVALID_INDEX, "ERROR: Word index out of range.");
        return;
    }
    log_message(LOG_DEBUG, "Word index %d is valid", word_index);
    
    // Insert new content at word_index
    // new_content might contain multiple words separated by spaces
    char *new_words[512];
    int new_word_count = 0;
    
    char *content_copy = (char *)malloc(strlen(new_content) + 1);
    strcpy(content_copy, new_content);
    
    log_message(LOG_DEBUG, "Parsing new content into words");
    token = strtok(content_copy, " ");
    while (token && new_word_count < 512) {
        new_words[new_word_count] = (char *)malloc(strlen(token) + 1);
        strcpy(new_words[new_word_count], token);
        log_message(LOG_DEBUG, "New word[%d] = '%s'", new_word_count, new_words[new_word_count]);
        new_word_count++;
        token = strtok(NULL, " ");
    }
    free(content_copy);
    log_message(LOG_DEBUG, "Inserting %d new words at position %d", new_word_count, word_index);
    
    // Build new sentence with inserted words
    char *new_sentence = (char *)malloc(MAX_SENTENCE_LEN);
    new_sentence[0] = '\0';
    
    int pos = 0;
    // Add words before insertion point
    log_message(LOG_DEBUG, "Building new sentence: adding words before insertion point");
    for (int i = 0; i < word_index; i++) {
        if (pos > 0) strcat(new_sentence, " ");
        strcat(new_sentence, words[i]);
        pos++;
    }
    
    // Add new words
    log_message(LOG_DEBUG, "Adding new words at insertion point");
    for (int i = 0; i < new_word_count; i++) {
        if (pos > 0) strcat(new_sentence, " ");
        strcat(new_sentence, new_words[i]);
        pos++;
    }
    
    // Add remaining words
    log_message(LOG_DEBUG, "Adding remaining words after insertion point");
    for (int i = word_index; i < word_count; i++) {
        if (pos > 0) strcat(new_sentence, " ");
        strcat(new_sentence, words[i]);
        pos++;
    }
    
    log_message(LOG_DEBUG, "New sentence constructed: '%s' (total words: %d)", new_sentence, pos);
    
    // Update session buffer
    free(session->current_sentence_buffer);
    session->current_sentence_buffer = new_sentence;
    
    // Cleanup
    for (int i = 0; i < word_count; i++) free(words[i]);
    for (int i = 0; i < new_word_count; i++) free(new_words[i]);
    
    pthread_mutex_unlock(&g_write_sessions_mutex);
    
    log_message(LOG_INFO, "Word inserted. New sentence: '%s'", new_sentence);
    log_message(LOG_DEBUG, "=== UPDATE_WORD HANDLER END (SUCCESS) ===");
    send_message(socket_fd, RESP_OK, "Word updated");
}

void handle_ss_etirw(const char *payload, int payload_len, int socket_fd) {
    printf("STORAGE_DEBUG: ETIRW handler started\n"); fflush(stdout);

    // Parse payload: filename|sentence_index|session_token|word_index|content|word_index|content|...
    char filename[MAX_FILENAME_LEN] = {0};
    char sentence_idx_str[16] = {0};
    char session_token[256] = {0};
    
    int offset = 0;
    extract_string_from_payload(payload, payload_len, filename, &offset);
    extract_string_from_payload(payload, payload_len, sentence_idx_str, &offset);
    extract_string_from_payload(payload, payload_len, session_token, &offset);
    
    int sentence_index = atoi(sentence_idx_str);
    
    log_message(LOG_INFO, "ETIRW: %s[%d] (token: %s)", filename, sentence_index, session_token);

    // Parse word operations from payload
    typedef struct {
        int word_index;
        char text[1024];
    } WordOp;
    
    WordOp operations[256];
    int op_count = 0;
    
    // Parse all word operations from payload
    while (offset < payload_len) {
        char word_idx_str[16] = {0};
        char content[1024] = {0};

        // Call extraction normally
        extract_string_from_payload(payload, payload_len, word_idx_str, &offset);
        extract_string_from_payload(payload, payload_len, content, &offset);

        // Check if both extracted something valid
        int ok1 = (word_idx_str[0] != '\0');
        int ok2 = (content[0] != '\0');

        if (ok1 && ok2) {
            operations[op_count].word_index = atoi(word_idx_str);
            strncpy(operations[op_count].text, content,
                    sizeof(operations[op_count].text) - 1);
            op_count++;

            printf("STORAGE_DEBUG: Parsed operation %d: index=%d, text='%s'\n",
                op_count,
                operations[op_count - 1].word_index,
                operations[op_count - 1].text);
            fflush(stdout);

        } else {
            break;  // nothing more to parse
        }
    }

    
    printf("STORAGE_DEBUG: Parsed %d word operations from payload\n", op_count); fflush(stdout);
    
    // Find write session
    pthread_mutex_lock(&g_write_sessions_mutex);
    WriteSession *session = NULL;
    int session_idx = -1;
    
    for (int i = 0; i < g_write_sessions_count; i++) {
        if (strcmp(g_write_sessions[i].filename, filename) == 0 &&
            g_write_sessions[i].sentence_index == sentence_index &&
            strcmp(g_write_sessions[i].session_token, session_token) == 0) {
            session = &g_write_sessions[i];
            session_idx = i;
            break;
        }
    }
    
    if (!session) {
        pthread_mutex_unlock(&g_write_sessions_mutex);
        log_message(LOG_ERROR, "Write session not found");
        send_message(socket_fd, RESP_ERR_INVALID_SESSION_TOKEN, "Invalid session");
        return;
    }
    
    // *** FIX: BUILD SENTENCE FROM OPERATIONS ***
    char *final_sentence = NULL;
    
    if (op_count > 0) {
        // Build sentence from operations - PASS the original sentence buffer too!
        final_sentence = build_sentence_from_operations(session->current_sentence_buffer, operations, op_count);
        printf("STORAGE_DEBUG: Built sentence from operations: '%s'\n", final_sentence); fflush(stdout);
    } else {
        // Fallback to session buffer if no operations
        final_sentence = (char *)malloc(strlen(session->current_sentence_buffer) + 1);
        strcpy(final_sentence, session->current_sentence_buffer);
        printf("STORAGE_DEBUG: Using session buffer: '%s'\n", final_sentence); fflush(stdout);
    }
    
    // Remove write session
    free(session->current_sentence_buffer);
    for (int i = session_idx; i < g_write_sessions_count - 1; i++) {
        g_write_sessions[i] = g_write_sessions[i + 1];
    }
    g_write_sessions_count--;
    pthread_mutex_unlock(&g_write_sessions_mutex);
    
    // Verify session owns lock
    pthread_mutex_lock(&g_sentence_locks_mutex);
    int lock_found = 0;
    for (int i = 0; i < g_active_locks_count; i++) {
        if (strcmp(g_active_locks[i].filename, filename) == 0 && 
            g_active_locks[i].sentence_index == sentence_index &&
            strcmp(g_active_locks[i].session_token, session_token) == 0) {
            lock_found = 1;
            break;
        }
    }
    
    if (!lock_found) {
        pthread_mutex_unlock(&g_sentence_locks_mutex);
        log_message(LOG_ERROR, "Lock not found for session");
        free(final_sentence);
        send_message(socket_fd, RESP_ERR_INVALID_SESSION_TOKEN, "Lock not found");
        return;
    }
    pthread_mutex_unlock(&g_sentence_locks_mutex);
    
    // Load current file content
    int sentence_count = 0;
    char **sentences = load_file_and_parse_sentences(filename, &sentence_count);
    
    printf("STORAGE_DEBUG: Loaded %d sentences from file\n", sentence_count); fflush(stdout);
    
    int success = 0;
    
    if (!sentences) {
        log_message(LOG_ERROR, "Failed to load file: %s", filename);
        free(final_sentence);
        send_message(socket_fd, RESP_ERR_FILE_NOT_FOUND, "Failed to load file");
        return;
    }
    
    // Validate sentence index
    if (sentence_index < 0 || sentence_index > sentence_count) {
        log_message(LOG_ERROR, "Invalid sentence index: %d (total: %d)", sentence_index, sentence_count);
        free_sentences(sentences, sentence_count);
        free(final_sentence);
        send_message(socket_fd, RESP_ERR_INVALID_SENTENCE_INDEX, "Invalid sentence index");
        return;
    }
    
    // Create backup for UNDO
    pthread_mutex_lock(&g_file_io_mutex);
    if (create_backup(filename) < 0) {
        log_message(LOG_WARN, "Failed to create backup");
    }
    
    // Update the sentence - USE final_sentence INSTEAD OF modified_content
    if (sentence_index < sentence_count) {
        // Replace existing sentence
        free(sentences[sentence_index]);
        sentences[sentence_index] = (char *)malloc(strlen(final_sentence) + 1);
        strcpy(sentences[sentence_index], final_sentence);
        printf("STORAGE_DEBUG: Replaced sentence[%d] with: '%s'\n", sentence_index, sentences[sentence_index]); fflush(stdout);
    } else {
        // Append new sentence - need to resize array
        char **new_sentences = (char **)realloc(sentences, (sentence_count + 1) * sizeof(char *));
        if (new_sentences) {
            sentences = new_sentences;
            sentences[sentence_count] = (char *)malloc(strlen(final_sentence) + 1);
            strcpy(sentences[sentence_count], final_sentence);
            printf("STORAGE_DEBUG: Appended new sentence[%d]: '%s'\n", sentence_count, sentences[sentence_count]); fflush(stdout);
            sentence_count++;
        } else {
            log_message(LOG_ERROR, "Failed to allocate memory for new sentence");
            free_sentences(sentences, sentence_count);
            pthread_mutex_unlock(&g_file_io_mutex);
            free(final_sentence);
            send_message(socket_fd, RESP_ERR_SERVER_ERROR, "Memory allocation failed");
            return;
        }
    }
    
    // Save sentences back to file
    if (save_sentences_to_file(filename, sentences, sentence_count) < 0) {
        log_message(LOG_ERROR, "Failed to save file");
        free_sentences(sentences, sentence_count);
        pthread_mutex_unlock(&g_file_io_mutex);
        free(final_sentence);
        send_message(socket_fd, RESP_ERR_SERVER_ERROR, "Failed to save file");
        return;
    }
    
    pthread_mutex_unlock(&g_file_io_mutex);
    success = 1;
    
    // Release lock
    if (release_sentence_lock(filename, sentence_index, session_token) < 0) {
        log_message(LOG_ERROR, "Failed to release lock");
    }
    
    free_sentences(sentences, sentence_count);
    free(final_sentence);
    
    if (success) {
        // Calculate file size after write
        pthread_mutex_lock(&g_file_io_mutex);
        char filepath[512];
        snprintf(filepath, sizeof(filepath), "%s/%s", g_ss_config.storage_directory, filename);
        FILE *f = fopen(filepath, "r");
        long file_size = 0;
        if (f) {
            fseek(f, 0, SEEK_END);
            file_size = ftell(f);
            fclose(f);
        }
        pthread_mutex_unlock(&g_file_io_mutex);
        
        // Send success response with file size
        // Format: "Write completed and unlocked|<size>"
        char response[512];
        snprintf(response, sizeof(response), "Write completed and unlocked|%ld", file_size);
        send_message(socket_fd, RESP_OK, response);
        log_message(LOG_INFO, "Write operation completed: %s[%d] (size: %ld bytes)", filename, sentence_index, file_size);
        printf("STORAGE_DEBUG: ETIRW completed successfully (file size: %ld bytes)\n", file_size); fflush(stdout);
    }
}

void handle_ss_stream(const char *payload, int payload_len, int socket_fd) {
    // Parse payload: filename|
    char filename[MAX_FILENAME_LEN] = {0};
    int offset = 0;
    extract_string_from_payload(payload, payload_len, filename, &offset);
    
    log_message(LOG_INFO, "SS_STREAM: filename=%s", filename);
    
    // Build filepath
    char filepath[512];
    snprintf(filepath, sizeof(filepath), "%s/%s", g_ss_config.storage_directory, filename);
    
    // Open file for reading
    pthread_mutex_lock(&g_file_io_mutex);
    
    FILE *f = fopen(filepath, "r");
    if (!f) {
        pthread_mutex_unlock(&g_file_io_mutex);
        log_message(LOG_WARN, "File not found for STREAM: %s", filepath);
        send_message(socket_fd, RESP_ERR_FILE_NOT_FOUND, "File not found");
        return;
    }
    
    // Read and stream words one by one
    char word[512];
    int word_count = 0;
    
    while (fscanf(f, " %511s", word) == 1) {
        // Send word
        if (send(socket_fd, word, strlen(word), 0) < 0) {
            log_message(LOG_ERROR, "Failed to send word: %s", strerror(errno));
            break;
        }
        
        // Send space separator
        if (send(socket_fd, " ", 1, 0) < 0) {
            log_message(LOG_ERROR, "Failed to send space separator");
            break;
        }
        
        word_count++;
        
        // Delay 0.1 seconds between words
        usleep(100000);
    }
    
    // Send explicit STOP packet to signal end of stream
    const char *stop_marker = "<<<STOP_STREAM>>>";
    if (send(socket_fd, stop_marker, strlen(stop_marker), 0) < 0) {
        log_message(LOG_ERROR, "Failed to send STOP_STREAM marker");
    } else {
        log_message(LOG_DEBUG, "STOP_STREAM marker sent successfully");
    }
    
    fclose(f);
    pthread_mutex_unlock(&g_file_io_mutex);
    
    log_message(LOG_INFO, "Stream completed: %s (%d words)", filepath, word_count);
}

void handle_ss_create(const char *payload, int payload_len, int socket_fd) {
    // Parse payload: filename|username|
    char filename[MAX_FILENAME_LEN] = {0};
    char username[MAX_USERNAME_LEN] = {0};
    
    int offset = 0;
    extract_string_from_payload(payload, payload_len, filename, &offset);
    extract_string_from_payload(payload, payload_len, username, &offset);
    
    log_message(LOG_INFO, "SS_CREATE: filename=%s, user=%s", filename, username);
    
    // Validate filename (prevent directory traversal)
    if (strchr(filename, '/') || strchr(filename, '\\')) {
        log_message(LOG_ERROR, "Invalid filename (contains path separators): %s", filename);
        send_message(socket_fd, RESP_ERR_INVALID_INDEX, "Invalid filename");
        return;
    }
    
    // Build full filepath
    char filepath[512];
    snprintf(filepath, sizeof(filepath), "%s/%s", g_ss_config.storage_directory, filename);
    
    // Check if file already exists
    FILE *check = fopen(filepath, "r");
    if (check) {
        fclose(check);
        log_message(LOG_WARN, "File already exists: %s", filepath);
        send_message(socket_fd, RESP_ERR_FILE_EXISTS, "File already exists");
        return;
    }
    
    // Create empty file
    FILE *f = fopen(filepath, "w");
    if (!f) {
        log_message(LOG_ERROR, "Failed to create file: %s (errno=%d)", filepath, errno);
        send_message(socket_fd, RESP_ERR_SERVER_ERROR, "Failed to create file");
        return;
    }
    
    fclose(f);
    
    log_message(LOG_INFO, "File created successfully: %s", filepath);
    
    // Send success response
    send_message(socket_fd, RESP_OK, "File created");
}

void handle_ss_undo(const char *payload, int payload_len, int socket_fd) {
    // Parse payload: filename|
    char filename[MAX_FILENAME_LEN] = {0};
    int offset = 0;
    extract_string_from_payload(payload, payload_len, filename, &offset);
    
    log_message(LOG_INFO, "SS_UNDO: filename=%s", filename);
    
    // Build filepaths
    char filepath[512];
    char backup_path[520];  // Increased size to accommodate .undo extension
    char temp_path[520];
    snprintf(filepath, sizeof(filepath), "%s/%s", g_ss_config.storage_directory, filename);
    snprintf(backup_path, sizeof(backup_path), "%s.undo", filepath);
    snprintf(temp_path, sizeof(temp_path), "%s.undo.tmp", filepath);
    
    pthread_mutex_lock(&g_file_io_mutex);
    
    // Check if backup exists
    FILE *backup_file = fopen(backup_path, "r");
    if (!backup_file) {
        pthread_mutex_unlock(&g_file_io_mutex);
        log_message(LOG_WARN, "No backup file to undo: %s", backup_path);
        send_message(socket_fd, RESP_ERR_SERVER_ERROR, "No backup to restore");
        return;
    }
    fclose(backup_file);
    
    // IMPROVEMENT: Save current file content to temp before restoring
    // This enables "redo" functionality and makes double UNDO harmless
    // Step 1: Copy current main file to temp
    FILE *src = fopen(filepath, "rb");
    if (src) {
        FILE *dst = fopen(temp_path, "wb");
        if (dst) {
            char buffer[4096];
            size_t bytes;
            while ((bytes = fread(buffer, 1, sizeof(buffer), src)) > 0) {
                fwrite(buffer, 1, bytes, dst);
            }
            fclose(dst);
        }
        fclose(src);
    }
    
    // Step 2: Restore backup to main file (rename is atomic)
    if (rename(backup_path, filepath) < 0) {
        // Cleanup temp file on error
        unlink(temp_path);
        pthread_mutex_unlock(&g_file_io_mutex);
        log_message(LOG_ERROR, "Failed to restore from backup: %s", backup_path);
        send_message(socket_fd, RESP_ERR_SERVER_ERROR, "Failed to restore file");
        return;
    }
    
    // Step 3: Move temp to backup location (enables redo/double undo)
    if (rename(temp_path, backup_path) < 0) {
        // Not critical if this fails - undo still succeeded
        log_message(LOG_WARN, "Failed to recreate backup after undo: %s", backup_path);
    }
    
    pthread_mutex_unlock(&g_file_io_mutex);
    
    log_message(LOG_INFO, "File restored from backup: %s (backup recreated for redo)", filepath);
    send_message(socket_fd, RESP_OK, "File restored");
}

void handle_ss_info(const char *payload __attribute__((unused)), int payload_len __attribute__((unused)), int socket_fd) {
    send_message(socket_fd, RESP_OK, "Info - stub");
}

void handle_ss_delete(const char *payload, int payload_len, int socket_fd) {
    // Parse payload: filename|
    char filename[MAX_FILENAME_LEN] = {0};
    int offset = 0;
    extract_string_from_payload(payload, payload_len, filename, &offset);
    
    log_message(LOG_INFO, "SS_DELETE: filename=%s", filename);
    
    // CRITICAL: Check for active write sessions before deletion
    // Prevents deleting files that are currently being edited
    char active_user[MAX_USERNAME_LEN] = {0};
    
    // Check for active write sessions
    pthread_mutex_lock(&g_write_sessions_mutex);
    int has_active_write = 0;
    
    for (int i = 0; i < g_write_sessions_count; i++) {
        if (strcmp(g_write_sessions[i].filename, filename) == 0) {
            has_active_write = 1;
            log_message(LOG_WARN, "Cannot delete %s: active write session exists", filename);
            break;
        }
    }
    pthread_mutex_unlock(&g_write_sessions_mutex);
    
    // Check for locked sentences (these have user information)
    pthread_mutex_lock(&g_sentence_locks_mutex);
    int has_locked_sentences = 0;
    
    for (int i = 0; i < g_active_locks_count; i++) {
        if (strcmp(g_active_locks[i].filename, filename) == 0) {
            has_locked_sentences = 1;
            strncpy(active_user, g_active_locks[i].locked_by_user, MAX_USERNAME_LEN - 1);
            log_message(LOG_WARN, "Cannot delete %s: sentence lock held by %s", 
                       filename, active_user);
            break;
        }
    }
    pthread_mutex_unlock(&g_sentence_locks_mutex);
    
    // Reject deletion if file is being edited
    if (has_active_write || has_locked_sentences) {
        char error_msg[256];
        if (active_user[0] != '\0') {
            snprintf(error_msg, sizeof(error_msg), 
                    "Cannot delete file: currently being edited by %s", active_user);
        } else {
            snprintf(error_msg, sizeof(error_msg), 
                    "Cannot delete file: currently being edited");
        }
        send_message(socket_fd, RESP_ERR_ACCESS_DENIED, error_msg);
        return;
    }
    
    // Build filepath
    char filepath[512];
    snprintf(filepath, sizeof(filepath), "%s/%s", g_ss_config.storage_directory, filename);
    
    // Delete main file and .undo backup
    pthread_mutex_lock(&g_file_io_mutex);
    
    if (unlink(filepath) < 0) {
        pthread_mutex_unlock(&g_file_io_mutex);
        log_message(LOG_WARN, "Failed to delete file: %s (errno: %d)", filepath, errno);
        send_message(socket_fd, RESP_ERR_SERVER_ERROR, "Failed to delete file");
        return;
    }
    
    // Also delete backup file if it exists
    char backup_path[520];  // Increased size to accommodate .undo extension
    snprintf(backup_path, sizeof(backup_path), "%s.undo", filepath);
    unlink(backup_path);  // Don't fail if backup doesn't exist
    
    pthread_mutex_unlock(&g_file_io_mutex);
    
    log_message(LOG_INFO, "File deleted: %s", filepath);
    send_message(socket_fd, RESP_OK, "File deleted");
}


void handle_ss_create_checkpoint(const char *payload, int payload_len, int socket_fd) {
    // Parse payload: filename|tag|username|
    char filename[MAX_FILENAME_LEN] = {0};
    char tag[64] = {0};
    char username[MAX_USERNAME_LEN] = {0};
    
    int offset = 0;
    extract_string_from_payload(payload, payload_len, filename, &offset);
    extract_string_from_payload(payload, payload_len, tag, &offset);
    extract_string_from_payload(payload, payload_len, username, &offset);
    
    log_message(LOG_INFO, "CREATE_CHECKPOINT: filename=%s, tag=%s, user=%s", filename, tag, username);
    
    // Validate filename
    if (!file_exists(filename)) {
        log_message(LOG_WARN, "File not found: %s", filename);
        send_message(socket_fd, RESP_ERR_FILE_NOT_FOUND, "File not found");
        return;
    }
    
    // Create checkpoint directory if it doesn't exist
    char checkpoint_dir[512];
    snprintf(checkpoint_dir, sizeof(checkpoint_dir), "%s/checkpoints", g_ss_config.storage_directory);
    mkdir(checkpoint_dir, 0755);
    
    // Create file-specific checkpoint directory
    char file_checkpoint_dir[512];
    snprintf(file_checkpoint_dir, sizeof(file_checkpoint_dir), "%s/%s", checkpoint_dir, filename);
    mkdir(file_checkpoint_dir, 0755);
    
    // Build checkpoint file path
    char checkpoint_path[512];
    snprintf(checkpoint_path, sizeof(checkpoint_path), "%s/%s", file_checkpoint_dir, tag);
    
    pthread_mutex_lock(&g_file_io_mutex);
    
    // Copy current file to checkpoint
    char filepath[512];
    snprintf(filepath, sizeof(filepath), "%s/%s", g_ss_config.storage_directory, filename);
    
    FILE *src = fopen(filepath, "rb");
    if (!src) {
        pthread_mutex_unlock(&g_file_io_mutex);
        log_message(LOG_ERROR, "Failed to open source file: %s", filepath);
        send_message(socket_fd, RESP_ERR_SERVER_ERROR, "Failed to read file");
        return;
    }
    
    FILE *dst = fopen(checkpoint_path, "wb");
    if (!dst) {
        fclose(src);
        pthread_mutex_unlock(&g_file_io_mutex);
        log_message(LOG_ERROR, "Failed to create checkpoint file: %s", checkpoint_path);
        send_message(socket_fd, RESP_ERR_SERVER_ERROR, "Failed to create checkpoint");
        return;
    }
    
    // Copy file content
    char buffer[4096];
    size_t bytes;
    while ((bytes = fread(buffer, 1, sizeof(buffer), src)) > 0) {
        fwrite(buffer, 1, bytes, dst);
    }
    
    fclose(src);
    fclose(dst);
    
    pthread_mutex_unlock(&g_file_io_mutex);
    
    // Add to checkpoint list
    pthread_mutex_lock(&g_checkpoints_mutex);
    
    g_checkpoints = (CheckpointInfo *)realloc(g_checkpoints, 
                                             (g_checkpoint_count + 1) * sizeof(CheckpointInfo));
    
    CheckpointInfo *cp = &g_checkpoints[g_checkpoint_count];
    strncpy(cp->filename, filename, MAX_FILENAME_LEN - 1);
    strncpy(cp->tag, tag, 63);
    strncpy(cp->created_by, username, MAX_USERNAME_LEN - 1);
    cp->timestamp = time(NULL);
    strncpy(cp->checkpoint_path, checkpoint_path, 511);
    
    g_checkpoint_count++;
    
    pthread_mutex_unlock(&g_checkpoints_mutex);
    
    log_message(LOG_INFO, "Checkpoint created: %s tag %s at %s", filename, tag, checkpoint_path);
    send_message(socket_fd, RESP_OK, "Checkpoint created");
}

void handle_ss_view_checkpoint(const char *payload, int payload_len, int socket_fd) {
    // Parse payload: filename|tag|
    char filename[MAX_FILENAME_LEN] = {0};
    char tag[64] = {0};
    
    int offset = 0;
    extract_string_from_payload(payload, payload_len, filename, &offset);
    extract_string_from_payload(payload, payload_len, tag, &offset);
    
    log_message(LOG_INFO, "VIEW_CHECKPOINT: filename=%s, tag=%s", filename, tag);
    
    // Find checkpoint
    pthread_mutex_lock(&g_checkpoints_mutex);
    
    char checkpoint_path[512] = {0};
    for (int i = 0; i < g_checkpoint_count; i++) {
        if (strcmp(g_checkpoints[i].filename, filename) == 0 && 
            strcmp(g_checkpoints[i].tag, tag) == 0) {
            strncpy(checkpoint_path, g_checkpoints[i].checkpoint_path, 511);
            break;
        }
    }
    
    pthread_mutex_unlock(&g_checkpoints_mutex);
    
    if (strlen(checkpoint_path) == 0) {
        log_message(LOG_WARN, "Checkpoint not found: %s tag %s", filename, tag);
        send_message(socket_fd, RESP_ERR_FILE_NOT_FOUND, "Checkpoint not found");
        return;
    }
    
    // Read checkpoint content
    pthread_mutex_lock(&g_file_io_mutex);
    
    FILE *f = fopen(checkpoint_path, "r");
    if (!f) {
        pthread_mutex_unlock(&g_file_io_mutex);
        log_message(LOG_ERROR, "Failed to open checkpoint: %s", checkpoint_path);
        send_message(socket_fd, RESP_ERR_SERVER_ERROR, "Failed to read checkpoint");
        return;
    }
    
    // Get file size
    fseek(f, 0, SEEK_END);
    long file_size = ftell(f);
    fseek(f, 0, SEEK_SET);
    
    if (file_size <= 0) {
        fclose(f);
        pthread_mutex_unlock(&g_file_io_mutex);
        send_message(socket_fd, RESP_OK, "");
        return;
    }
    
    // Read content
    char *content = (char *)malloc(file_size + 1);
    if (!content) {
        fclose(f);
        pthread_mutex_unlock(&g_file_io_mutex);
        send_message(socket_fd, RESP_ERR_SERVER_ERROR, "Memory allocation failed");
        return;
    }
    
    size_t bytes_read = fread(content, 1, file_size, f);
    content[bytes_read] = '\0';
    fclose(f);
    
    pthread_mutex_unlock(&g_file_io_mutex);
    
    send_message(socket_fd, RESP_OK, content);
    free(content);
    
    log_message(LOG_INFO, "Checkpoint content sent: %s tag %s", filename, tag);
}

void handle_ss_revert_checkpoint(const char *payload, int payload_len, int socket_fd) {
    // Parse payload: filename|tag|
    char filename[MAX_FILENAME_LEN] = {0};
    char tag[64] = {0};
    
    int offset = 0;
    extract_string_from_payload(payload, payload_len, filename, &offset);
    extract_string_from_payload(payload, payload_len, tag, &offset);
    
    log_message(LOG_INFO, "REVERT_CHECKPOINT: filename=%s, tag=%s", filename, tag);
    
    // Find checkpoint
    pthread_mutex_lock(&g_checkpoints_mutex);
    
    char checkpoint_path[512] = {0};
    for (int i = 0; i < g_checkpoint_count; i++) {
        if (strcmp(g_checkpoints[i].filename, filename) == 0 && 
            strcmp(g_checkpoints[i].tag, tag) == 0) {
            strncpy(checkpoint_path, g_checkpoints[i].checkpoint_path, 511);
            break;
        }
    }
    
    pthread_mutex_unlock(&g_checkpoints_mutex);
    
    if (strlen(checkpoint_path) == 0) {
        log_message(LOG_WARN, "Checkpoint not found for revert: %s tag %s", filename, tag);
        send_message(socket_fd, RESP_ERR_FILE_NOT_FOUND, "Checkpoint not found");
        return;
    }
    
    // Build main file path
    char filepath[512];
    snprintf(filepath, sizeof(filepath), "%s/%s", g_ss_config.storage_directory, filename);
    
    pthread_mutex_lock(&g_file_io_mutex);
    
    // Create backup before revert (for safety)
    char backup_path[520];
    snprintf(backup_path, sizeof(backup_path), "%s.backup.%ld", filepath, time(NULL));
    
    // Backup current file
    FILE *src_current = fopen(filepath, "rb");
    FILE *dst_backup = fopen(backup_path, "wb");
    if (src_current && dst_backup) {
        char buffer[4096];
        size_t bytes;
        while ((bytes = fread(buffer, 1, sizeof(buffer), src_current)) > 0) {
            fwrite(buffer, 1, bytes, dst_backup);
        }
        fclose(src_current);
        fclose(dst_backup);
    }
    
    // Copy checkpoint to main file
    FILE *src_checkpoint = fopen(checkpoint_path, "rb");
    if (!src_checkpoint) {
        pthread_mutex_unlock(&g_file_io_mutex);
        log_message(LOG_ERROR, "Failed to open checkpoint for revert: %s", checkpoint_path);
        send_message(socket_fd, RESP_ERR_SERVER_ERROR, "Failed to read checkpoint");
        return;
    }
    
    FILE *dst_main = fopen(filepath, "wb");
    if (!dst_main) {
        fclose(src_checkpoint);
        pthread_mutex_unlock(&g_file_io_mutex);
        log_message(LOG_ERROR, "Failed to open main file for revert: %s", filepath);
        send_message(socket_fd, RESP_ERR_SERVER_ERROR, "Failed to write file");
        return;
    }
    
    // Copy checkpoint content to main file
    char buffer[4096];
    size_t bytes;
    while ((bytes = fread(buffer, 1, sizeof(buffer), src_checkpoint)) > 0) {
        fwrite(buffer, 1, bytes, dst_main);
    }
    
    fclose(src_checkpoint);
    fclose(dst_main);
    
    // Remove backup file (revert successful)
    unlink(backup_path);
    
    pthread_mutex_unlock(&g_file_io_mutex);
    
    log_message(LOG_INFO, "File reverted from checkpoint: %s to tag %s", filename, tag);
    send_message(socket_fd, RESP_OK, "File reverted successfully");
}

void handle_ss_list_checkpoints(const char *payload, int payload_len, int socket_fd) {
    // Parse payload: filename|
    char filename[MAX_FILENAME_LEN] = {0};
    
    int offset = 0;
    extract_string_from_payload(payload, payload_len, filename, &offset);
    
    log_message(LOG_INFO, "LIST_CHECKPOINTS: filename=%s", filename);
    
    pthread_mutex_lock(&g_checkpoints_mutex);
    
    // Build checkpoint list response
    char response[4096] = {0};
    int response_len = 0;
    
    response_len += snprintf(response + response_len, sizeof(response) - response_len,
                            "Checkpoints for '%s':\n", filename);
    response_len += snprintf(response + response_len, sizeof(response) - response_len,
                            "%-20s %-20s %-15s\n", "TAG", "CREATED BY", "TIMESTAMP");
    response_len += snprintf(response + response_len, sizeof(response) - response_len,
                            "%-20s %-20s %-15s\n", 
                            "--------------------", 
                            "--------------------", 
                            "---------------");
    
    int found = 0;
    for (int i = 0; i < g_checkpoint_count; i++) {
        if (strcmp(g_checkpoints[i].filename, filename) == 0) {
            found = 1;
            char time_str[32];
            struct tm *tm_info = localtime(&g_checkpoints[i].timestamp);
            strftime(time_str, sizeof(time_str), "%Y-%m-%d %H:%M", tm_info);
            
            response_len += snprintf(response + response_len, sizeof(response) - response_len,
                                    "%-20s %-20s %-15s\n",
                                    g_checkpoints[i].tag, 
                                    g_checkpoints[i].created_by,
                                    time_str);
        }
    }
    
    pthread_mutex_unlock(&g_checkpoints_mutex);
    
    if (!found) {
        snprintf(response, sizeof(response), "No checkpoints found for '%s'", filename);
    }
    
    send_message(socket_fd, RESP_OK, response);
    log_message(LOG_INFO, "Checkpoint list sent for: %s", filename);
}

// Similar implementations for handle_ss_revert_checkpoint and handle_ss_list_checkpoints


/* ============================================================================
   SENTENCE PARSING & FILE I/O HELPERS
   ============================================================================ */

// Parse sentences from file content using ., !, ? as delimiters
char **load_file_and_parse_sentences(const char *filename, int *sentence_count) {
    // Build filepath
    char filepath[512];
    snprintf(filepath, sizeof(filepath), "%s/%s", g_ss_config.storage_directory, filename);

    printf("STORAGE_DEBUG: Loading sentences from: %s\n", filepath); fflush(stdout);

    
    log_message(LOG_INFO, "Loading sentences from: %s", filepath);
    
    // Read file content
    FILE *f = fopen(filepath, "r");
    if (!f) {
        log_message(LOG_WARN, "File not found: %s", filepath);
        printf("STORAGE_DEBUG: File not found or cannot open: %s\n", filepath); fflush(stdout);

        *sentence_count = 0;
        return NULL;
    }
    
    // Get file size
    fseek(f, 0, SEEK_END);
    long file_size = ftell(f);
    fseek(f, 0, SEEK_SET);

    printf("STORAGE_DEBUG: File size: %ld bytes\n", file_size); fflush(stdout);

    if (file_size == 0) {
        printf("STORAGE_DEBUG: File is empty, returning empty sentences\n"); fflush(stdout);
        fclose(f);
        *sentence_count = 0;
         // Return empty array instead of NULL
         char **empty_sentences = (char **)malloc(sizeof(char *));
         return empty_sentences;
    }
    
    
    // Read entire file
    char *content = (char *)malloc(file_size + 1);
    if (!content) {
        log_message(LOG_ERROR, "Memory allocation failed");
        fclose(f);
        *sentence_count = 0;
        return NULL;
    }
    
    size_t bytes_read = fread(content, 1, file_size, f);
    content[bytes_read] = '\0';
    fclose(f);
    
    // Parse sentences
    char **sentences = NULL;
    int count = 0;
    int capacity = 10;
    
    sentences = (char **)malloc(capacity * sizeof(char *));
    if (!sentences) {
        free(content);
        *sentence_count = 0;
        return NULL;
    }
    
    // Tokenize by sentence delimiters: ., !, ?
    char *current_sentence = (char *)malloc(MAX_SENTENCE_LEN);
    int sent_idx = 0;
    
    for (size_t i = 0; i <= bytes_read; i++) {
        current_sentence[sent_idx] = content[i];
        
        // Check if we hit a delimiter
        if (content[i] == '.' || content[i] == '!' || content[i] == '?') {
            sent_idx++;
            
            // Null-terminate and add to sentences
            current_sentence[sent_idx] = '\0';
            
            // Trim whitespace from beginning
            char *trimmed = current_sentence;
            while (*trimmed && isspace(*trimmed)) {
                trimmed++;
            }
            
            // FIX: Always add sentence, even if empty (for consecutive delimiters like "Hello!!!")
            // This ensures "Hello!!!" creates 3 sentences: "Hello!", "!", "!"
            if (count >= capacity) {
                capacity *= 2;
                sentences = (char **)realloc(sentences, capacity * sizeof(char *));
            }
            sentences[count] = (char *)malloc(strlen(trimmed) + 1);
            strcpy(sentences[count], trimmed);
            count++;
            log_message(LOG_DEBUG, "Parsed sentence %d: %s", count - 1, trimmed);
            
            sent_idx = 0;
            
            // Skip whitespace after delimiter
            while (i + 1 < bytes_read && isspace(content[i + 1])) {
                i++;
            }
        } else if (content[i] == '\0') {
            // End of file without final delimiter
            if (sent_idx > 0) {
                current_sentence[sent_idx] = '\0';
                char *trimmed = current_sentence;
                while (*trimmed && isspace(*trimmed)) {
                    trimmed++;
                }
                if (strlen(trimmed) > 0) {
                    if (count >= capacity) {
                        capacity *= 2;
                        sentences = (char **)realloc(sentences, capacity * sizeof(char *));
                    }
                    sentences[count] = (char *)malloc(strlen(trimmed) + 1);
                    strcpy(sentences[count], trimmed);
                    count++;
                    log_message(LOG_DEBUG, "Parsed sentence %d: %s", count - 1, trimmed);
                }
            }
        } else {
            sent_idx++;
        }
    }
    
    free(current_sentence);
    free(content);
    
    *sentence_count = count;
    log_message(LOG_INFO, "Parsed %d sentences from: %s", count, filename);
    
    return sentences;
}

// Save sentences back to file
int save_sentences_to_file(const char *filename, char **sentences, int sentence_count) {
    // Build filepath
    char filepath[512];
    snprintf(filepath, sizeof(filepath), "%s/%s", g_ss_config.storage_directory, filename);

     
    printf("STORAGE_DEBUG: Saving to file: %s\n", filepath); fflush(stdout);
    printf("STORAGE_DEBUG: Number of sentences: %d\n", sentence_count); fflush(stdout);
    
    log_message(LOG_INFO, "Saving %d sentences to: %s", sentence_count, filepath);
    
    if (sentence_count == 0) {
        printf("STORAGE_DEBUG: WARNING - No sentences to save!\n"); fflush(stdout);
    }

    FILE *f = fopen(filepath, "w");
    if (!f) {
        log_message(LOG_ERROR, "Failed to open file for writing: %s", filepath);
        return -1;
    }
    
    // Write sentences with space between them
    for (int i = 0; i < sentence_count; i++) {
        if (sentences[i]) {
            printf("STORAGE_DEBUG: Writing sentence[%d]: '%s'\n", i, sentences[i]); fflush(stdout);
            fprintf(f, "%s", sentences[i]);
            if (i < sentence_count - 1) {
                fprintf(f, " ");
            }
        }
        else {
            printf("STORAGE_DEBUG: WARNING - sentences[%d] is NULL!\n", i); fflush(stdout);
        }
    }

     // Flush and close
     fflush(f);
     fclose(f);
     
     printf("STORAGE_DEBUG: File save completed\n"); fflush(stdout);

   // Verify the file was written
   FILE *check = fopen(filepath, "r");
   if (check) {
       fseek(check, 0, SEEK_END);
       long size = ftell(check);
       fclose(check);
       printf("STORAGE_DEBUG: File verification - size: %ld bytes\n", size); fflush(stdout);
   }
   else {
    printf("STORAGE_DEBUG: ERROR - Cannot verify file after writing!\n"); fflush(stdout);
    }
   
   log_message(LOG_INFO, "Saved sentences to: %s", filepath);
   return 0;
}

// Count words in a sentence (space-delimited)
int count_words_in_sentence(const char *sentence) {
    if (!sentence || strlen(sentence) == 0) {
        return 0;
    }
    
    int count = 0;
    int in_word = 0;
    
    for (size_t i = 0; i < strlen(sentence); i++) {
        if (isspace(sentence[i])) {
            if (in_word) {
                in_word = 0;
            }
        } else {
            if (!in_word) {
                count++;
                in_word = 1;
            }
        }
    }
    
    return count;
}

// Update a word in a sentence
char *update_word_in_sentence(const char *sentence, int word_index, const char *new_content) {
    if (!sentence || word_index < 0) {
        return NULL;
    }
    
    char *result = (char *)malloc(MAX_SENTENCE_LEN);
    if (!result) return NULL;
    
    memset(result, 0, MAX_SENTENCE_LEN);
    
    // Tokenize sentence
    char *sentence_copy = (char *)malloc(strlen(sentence) + 1);
    strcpy(sentence_copy, sentence);
    
    char **words = NULL;
    int word_count = 0;
    int capacity = 10;
    
    words = (char **)malloc(capacity * sizeof(char *));
    
    char *token = strtok(sentence_copy, " ");
    while (token && word_count < capacity) {
        words[word_count] = (char *)malloc(strlen(token) + 1);
        strcpy(words[word_count], token);
        word_count++;
        token = strtok(NULL, " ");
    }
    
    free(sentence_copy);
    
    // Rebuild sentence with updated word
    if (word_index < word_count) {
        free(words[word_index]);
        words[word_index] = (char *)malloc(strlen(new_content) + 1);
        strcpy(words[word_index], new_content);
    }
    
    // Join words back
    for (int i = 0; i < word_count; i++) {
        if (i > 0) strcat(result, " ");
        strcat(result, words[i]);
        free(words[i]);
    }
    free(words);
    
    return result;
}

// Free sentence array
void free_sentences(char **sentences, int count) {
    if (sentences) {
        for (int i = 0; i < count; i++) {
            if (sentences[i]) {
                free(sentences[i]);
            }
        }
        free(sentences);
    }
}

/* ============================================================================
   SENTENCE LOCKING HELPERS
   ============================================================================ */

// Acquire lock on a sentence
int acquire_sentence_lock(const char *filename, int sentence_index, 
                          const char *username, char *session_token, int socket_fd) {
    pthread_mutex_lock(&g_sentence_locks_mutex);
    
    // Check if already locked
    for (int i = 0; i < g_active_locks_count; i++) {
        if (strcmp(g_active_locks[i].filename, filename) == 0 && 
            g_active_locks[i].sentence_index == sentence_index) {
            pthread_mutex_unlock(&g_sentence_locks_mutex);
            log_message(LOG_WARN, "Sentence already locked: %s[%d] by %s", 
                       filename, sentence_index, g_active_locks[i].locked_by_user);
            return -1;  // Already locked
        }
    }
    
    // Add new lock
    g_active_locks = (SentenceLock *)realloc(g_active_locks, 
                                            (g_active_locks_count + 1) * sizeof(SentenceLock));
    
    SentenceLock *lock = &g_active_locks[g_active_locks_count];
    strncpy(lock->filename, filename, MAX_FILENAME_LEN - 1);
    lock->sentence_index = sentence_index;
    strncpy(lock->locked_by_user, username, MAX_USERNAME_LEN - 1);
    lock->lock_acquired_time = time(NULL);
    strncpy(lock->session_token, session_token, 255);
    lock->socket_fd = socket_fd;  // Track socket for cleanup
    
    g_active_locks_count++;
    
    pthread_mutex_unlock(&g_sentence_locks_mutex);
    
    log_message(LOG_INFO, "Sentence locked: %s[%d] by %s (token: %s)", 
               filename, sentence_index, username, session_token);
    
    return 0;
}

// Release lock on a sentence
int release_sentence_lock(const char *filename, int sentence_index, 
                          const char *session_token) {
    pthread_mutex_lock(&g_sentence_locks_mutex);
    
    for (int i = 0; i < g_active_locks_count; i++) {
        if (strcmp(g_active_locks[i].filename, filename) == 0 && 
            g_active_locks[i].sentence_index == sentence_index &&
            strcmp(g_active_locks[i].session_token, session_token) == 0) {
            
            log_message(LOG_INFO, "Sentence unlocked: %s[%d]", filename, sentence_index);
            
            // Remove lock
            for (int j = i; j < g_active_locks_count - 1; j++) {
                g_active_locks[j] = g_active_locks[j + 1];
            }
            g_active_locks_count--;
            
            pthread_mutex_unlock(&g_sentence_locks_mutex);
            return 0;
        }
    }
    
    pthread_mutex_unlock(&g_sentence_locks_mutex);
    log_message(LOG_WARN, "Lock not found: %s[%d]", filename, sentence_index);
    
    return -1;
}

// Cleanup all locks and sessions for a disconnected socket
void cleanup_connection_locks(int socket_fd) {
    log_message(LOG_WARN, "Cleaning up locks for disconnected socket %d", socket_fd);
    
    // Clean up sentence locks
    pthread_mutex_lock(&g_sentence_locks_mutex);
    
    int removed_locks = 0;
    for (int i = g_active_locks_count - 1; i >= 0; i--) {
        if (g_active_locks[i].socket_fd == socket_fd) {
            log_message(LOG_WARN, "Releasing orphaned lock: %s[%d] (token: %s, user: %s)",
                       g_active_locks[i].filename,
                       g_active_locks[i].sentence_index,
                       g_active_locks[i].session_token,
                       g_active_locks[i].locked_by_user);
            
            // Remove by shifting array
            for (int j = i; j < g_active_locks_count - 1; j++) {
                g_active_locks[j] = g_active_locks[j + 1];
            }
            g_active_locks_count--;
            removed_locks++;
        }
    }
    
    pthread_mutex_unlock(&g_sentence_locks_mutex);
    
    // Clean up write sessions
    pthread_mutex_lock(&g_write_sessions_mutex);
    
    int removed_sessions = 0;
    for (int i = g_write_sessions_count - 1; i >= 0; i--) {
        if (g_write_sessions[i].socket_fd == socket_fd) {
            log_message(LOG_WARN, "Removing orphaned write session: %s[%d] (token: %s)",
                       g_write_sessions[i].filename,
                       g_write_sessions[i].sentence_index,
                       g_write_sessions[i].session_token);
            
            // Free the sentence buffer if allocated
            if (g_write_sessions[i].current_sentence_buffer) {
                free(g_write_sessions[i].current_sentence_buffer);
            }
            
            // Remove by shifting array
            for (int j = i; j < g_write_sessions_count - 1; j++) {
                g_write_sessions[j] = g_write_sessions[j + 1];
            }
            g_write_sessions_count--;
            removed_sessions++;
        }
    }
    
    pthread_mutex_unlock(&g_write_sessions_mutex);
    
    if (removed_locks > 0 || removed_sessions > 0) {
        log_message(LOG_INFO, "Cleanup complete: removed %d locks, %d sessions for socket %d",
                   removed_locks, removed_sessions, socket_fd);
    } else {
        log_message(LOG_DEBUG, "No orphaned locks or sessions found for socket %d", socket_fd);
    }
}

// Check if sentence is locked
int is_sentence_locked(const char *filename, int sentence_index) {
    pthread_mutex_lock(&g_sentence_locks_mutex);
    
    for (int i = 0; i < g_active_locks_count; i++) {
        if (strcmp(g_active_locks[i].filename, filename) == 0 && 
            g_active_locks[i].sentence_index == sentence_index) {
            pthread_mutex_unlock(&g_sentence_locks_mutex);
            return 1;  // Locked
        }
    }
    
    pthread_mutex_unlock(&g_sentence_locks_mutex);
    return 0;  // Not locked
}

// Get owner of sentence lock
const char *get_lock_owner(const char *filename, int sentence_index) {
    static char owner[MAX_USERNAME_LEN];
    memset(owner, 0, MAX_USERNAME_LEN);
    
    pthread_mutex_lock(&g_sentence_locks_mutex);
    
    for (int i = 0; i < g_active_locks_count; i++) {
        if (strcmp(g_active_locks[i].filename, filename) == 0 && 
            g_active_locks[i].sentence_index == sentence_index) {
            strncpy(owner, g_active_locks[i].locked_by_user, MAX_USERNAME_LEN - 1);
            pthread_mutex_unlock(&g_sentence_locks_mutex);
            return owner;
        }
    }
    
    pthread_mutex_unlock(&g_sentence_locks_mutex);
    return NULL;
}

/* ============================================================================
   FILE MANAGEMENT HELPERS
   ============================================================================ */

// Create backup of file for UNDO
int create_backup(const char *filename) {
    char filepath[512];
    char backup_path[512];
    
    snprintf(filepath, sizeof(filepath), "%s/%s", g_ss_config.storage_directory, filename);
    snprintf(backup_path, sizeof(backup_path), "%s/%s.undo", g_ss_config.storage_directory, filename);
    
    // Copy file to .undo
    FILE *src = fopen(filepath, "rb");
    if (!src) {
        log_message(LOG_WARN, "Source file not found for backup: %s", filepath);
        return -1;
    }
    
    FILE *dst = fopen(backup_path, "wb");
    if (!dst) {
        log_message(LOG_ERROR, "Failed to create backup: %s", backup_path);
        fclose(src);
        return -1;
    }
    
    char buffer[4096];
    size_t bytes;
    while ((bytes = fread(buffer, 1, sizeof(buffer), src)) > 0) {
        fwrite(buffer, 1, bytes, dst);
    }
    
    fclose(src);
    fclose(dst);
    
    log_message(LOG_INFO, "Backup created: %s", backup_path);
    return 0;
}

// Check if file exists
int file_exists(const char *filename) {
    char filepath[512];
    snprintf(filepath, sizeof(filepath), "%s/%s", g_ss_config.storage_directory, filename);
    
    FILE *f = fopen(filepath, "r");
    if (f) {
        fclose(f);
        return 1;
    }
    return 0;
}


//------------------LLM CODE ENDS-------------------------------------------------------------------------------------------------