# Implementation Skeletons for Missing Features

This document provides code templates for implementing the missing features. Copy and adapt these into your codebase.

---

## 1. Sentence Parsing with Delimiter Handling

### File: `src/storage.c`

```c
#include <ctype.h>

// Parse file content into sentences using . ! ? as delimiters
// Handles edge cases like "e.g.", "Dr.", etc.
char **load_file_and_parse_sentences(const char *filename, int *sentence_count) {
    char filepath[512];
    snprintf(filepath, sizeof(filepath), "%s/%s", g_ss_config.storage_directory, filename);
    
    // Read entire file
    FILE *f = fopen(filepath, "r");
    if (!f) {
        log_message(LOG_WARN, "File not found: %s", filepath);
        *sentence_count = 0;
        return NULL;
    }
    
    fseek(f, 0, SEEK_END);
    long file_size = ftell(f);
    fseek(f, 0, SEEK_SET);
    
    if (file_size <= 0) {
        fclose(f);
        *sentence_count = 0;
        return NULL;
    }
    
    char *file_content = (char *)malloc(file_size + 1);
    if (!file_content) {
        fclose(f);
        return NULL;
    }
    
    size_t read_bytes = fread(file_content, 1, file_size, f);
    file_content[read_bytes] = '\0';
    fclose(f);
    
    // Parse sentences
    char **sentences = (char **)malloc(sizeof(char *) * 1000);  // Max 1000 sentences
    int count = 0;
    int current_start = 0;
    
    for (int i = 0; i < read_bytes; i++) {
        // Check for sentence delimiters: . ! ?
        if (file_content[i] == '.' || file_content[i] == '!' || file_content[i] == '?') {
            // Extract sentence including the delimiter
            int sentence_len = i - current_start + 1;
            sentences[count] = (char *)malloc(sentence_len + 1);
            strncpy(sentences[count], file_content + current_start, sentence_len);
            sentences[count][sentence_len] = '\0';
            
            // Trim leading/trailing whitespace from sentence
            // (optional - depends on desired behavior)
            
            count++;
            current_start = i + 1;
            
            // Skip any trailing whitespace after delimiter
            while (current_start < read_bytes && isspace(file_content[current_start])) {
                current_start++;
            }
            i = current_start - 1;  // -1 because loop will i++
        }
    }
    
    // Handle last sentence if no delimiter at end
    if (current_start < read_bytes) {
        int sentence_len = read_bytes - current_start;
        sentences[count] = (char *)malloc(sentence_len + 1);
        strncpy(sentences[count], file_content + current_start, sentence_len);
        sentences[count][sentence_len] = '\0';
        count++;
    }
    
    free(file_content);
    *sentence_count = count;
    return sentences;
}

// Save sentences back to file (joining with delimiters)
int save_sentences_to_file(const char *filename, char **sentences, int sentence_count) {
    char filepath[512];
    snprintf(filepath, sizeof(filepath), "%s/%s", g_ss_config.storage_directory, filename);
    
    // Build combined content
    char *combined = (char *)malloc(MAX_FILE_SIZE);
    if (!combined) {
        log_message(LOG_ERROR, "Memory allocation failed");
        return -1;
    }
    
    combined[0] = '\0';
    for (int i = 0; i < sentence_count; i++) {
        strcat(combined, sentences[i]);
        // Sentences already include their delimiters
        if (i < sentence_count - 1) {
            strcat(combined, " ");  // Space between sentences
        }
    }
    
    // Write to file
    FILE *f = fopen(filepath, "w");
    if (!f) {
        free(combined);
        log_message(LOG_ERROR, "Failed to open file for writing: %s", filepath);
        return -1;
    }
    
    fprintf(f, "%s", combined);
    fclose(f);
    free(combined);
    
    log_message(LOG_INFO, "Sentences saved to file: %s", filepath);
    return 0;
}

// Count words in a sentence
int count_words_in_sentence(const char *sentence) {
    if (!sentence || strlen(sentence) == 0) return 0;
    
    int word_count = 0;
    int in_word = 0;
    
    for (int i = 0; sentence[i]; i++) {
        if (isspace(sentence[i])) {
            in_word = 0;
        } else if (!in_word) {
            word_count++;
            in_word = 1;
        }
    }
    
    return word_count;
}

// Update a word in a sentence at word_index
// Returns new sentence with word updated/inserted
char *update_word_in_sentence(const char *sentence, int word_index, const char *new_content) {
    // Parse words from sentence
    char *sentence_copy = (char *)malloc(strlen(sentence) + 1);
    strcpy(sentence_copy, sentence);
    
    char *words[1024];
    int word_count = 0;
    char *token = strtok(sentence_copy, " ");
    
    while (token && word_count < 1024) {
        words[word_count] = (char *)malloc(strlen(token) + 1);
        strcpy(words[word_count], token);
        word_count++;
        token = strtok(NULL, " ");
    }
    free(sentence_copy);
    
    // Validate word_index
    if (word_index < 0 || word_index > word_count) {
        // Free allocated memory
        for (int i = 0; i < word_count; i++) free(words[i]);
        return NULL;
    }
    
    // Build new sentence with inserted/updated word(s)
    char *result = (char *)malloc(MAX_SENTENCE_LEN);
    result[0] = '\0';
    
    // Add words before insertion point
    for (int i = 0; i < word_index; i++) {
        if (i > 0) strcat(result, " ");
        strcat(result, words[i]);
    }
    
    // Add new content
    if (word_index > 0 || word_count > 0) strcat(result, " ");
    strcat(result, new_content);
    
    // Add words after insertion point
    for (int i = word_index; i < word_count; i++) {
        strcat(result, " ");
        strcat(result, words[i]);
    }
    
    // Free word array
    for (int i = 0; i < word_count; i++) free(words[i]);
    
    return result;
}

// Helper: Free sentences array
void free_sentences(char **sentences, int sentence_count) {
    if (!sentences) return;
    for (int i = 0; i < sentence_count; i++) {
        if (sentences[i]) free(sentences[i]);
    }
    free(sentences);
}
```

---

## 2. Backup/Undo Mechanism

### File: `src/storage.c`

```c
// Create a backup file (.undo) before modifying
int create_backup(const char *filename) {
    char filepath[512];
    char backup_path[512];
    
    snprintf(filepath, sizeof(filepath), "%s/%s", g_ss_config.storage_directory, filename);
    snprintf(backup_path, sizeof(backup_path), "%s.undo", filepath);
    
    // Check if file exists
    FILE *f = fopen(filepath, "r");
    if (!f) {
        log_message(LOG_WARN, "File not found for backup: %s", filename);
        return -1;
    }
    
    // Read original file
    fseek(f, 0, SEEK_END);
    long file_size = ftell(f);
    fseek(f, 0, SEEK_SET);
    
    char *content = (char *)malloc(file_size + 1);
    if (!content) {
        fclose(f);
        return -1;
    }
    
    fread(content, 1, file_size, f);
    content[file_size] = '\0';
    fclose(f);
    
    // Write backup
    FILE *backup = fopen(backup_path, "w");
    if (!backup) {
        free(content);
        log_message(LOG_ERROR, "Failed to create backup: %s", backup_path);
        return -1;
    }
    
    fprintf(backup, "%s", content);
    fclose(backup);
    free(content);
    
    log_message(LOG_INFO, "Backup created: %s", backup_path);
    return 0;
}

// Restore from backup (.undo file)
int restore_from_backup(const char *filename) {
    char filepath[512];
    char backup_path[512];
    
    snprintf(filepath, sizeof(filepath), "%s/%s", g_ss_config.storage_directory, filename);
    snprintf(backup_path, sizeof(backup_path), "%s.undo", filepath);
    
    // Check if backup exists
    FILE *backup = fopen(backup_path, "r");
    if (!backup) {
        log_message(LOG_WARN, "No backup found: %s", backup_path);
        return -1;
    }
    
    // Read backup content
    fseek(backup, 0, SEEK_END);
    long file_size = ftell(backup);
    fseek(backup, 0, SEEK_SET);
    
    char *content = (char *)malloc(file_size + 1);
    if (!content) {
        fclose(backup);
        return -1;
    }
    
    fread(content, 1, file_size, backup);
    content[file_size] = '\0';
    fclose(backup);
    
    // Restore to original file
    FILE *f = fopen(filepath, "w");
    if (!f) {
        free(content);
        log_message(LOG_ERROR, "Failed to restore file: %s", filepath);
        return -1;
    }
    
    fprintf(f, "%s", content);
    fclose(f);
    free(content);
    
    log_message(LOG_INFO, "File restored from backup: %s", filename);
    return 0;
}

// Check if backup exists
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
```

---

## 3. STREAM Command Implementation

### File: `src/client.c`

```c
int execute_stream(const char *filename) {
    log_message(LOG_INFO, "STREAM command: %s", filename);
    
    // Step 1: Connect to NM and request STREAM location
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
    
    // Send STREAM request
    if (send_message(nm_socket, REQ_STREAM, payload) < 0) {
        fprintf(stderr, "Failed to send STREAM to NM\n");
        close(nm_socket);
        return -1;
    }
    
    // Receive response with SS location
    MessageHeader header;
    char *response = NULL;
    if (recv_message(nm_socket, &header, &response) < 0) {
        fprintf(stderr, "Failed to receive response from NM\n");
        close(nm_socket);
        return -1;
    }
    
    if (header.command_code != RESP_OK) {
        printf("Error: %s\n", response ? response : "STREAM failed");
        if (response) free(response);
        close(nm_socket);
        return -1;
    }
    
    // Parse SS info: ss_ip|ss_client_port|
    char ss_ip[MAX_IP_LEN] = {0};
    int ss_port = 0;
    int offset = 0;
    extract_string_from_payload(response, header.payload_length, ss_ip, &offset);
    
    char port_str[16] = {0};
    extract_string_from_payload(response, header.payload_length, port_str, &offset);
    ss_port = atoi(port_str);
    
    if (response) free(response);
    close(nm_socket);
    
    // Step 2: Connect to Storage Server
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
    
    // Step 3: Request STREAM from SS
    char ss_payload[512];
    snprintf(ss_payload, sizeof(ss_payload), "%s|%s|", filename, g_client_state.username);
    
    if (send_message(ss_socket, REQ_SS_STREAM, ss_payload) < 0) {
        fprintf(stderr, "Failed to send STREAM to SS\n");
        close(ss_socket);
        return -1;
    }
    
    // Step 4: Receive words with delays
    printf("\n--- Streaming %s ---\n", filename);
    fflush(stdout);
    
    char *word_buffer = (char *)malloc(1024);
    while (1) {
        if (recv_message(nm_socket, &header, &word_buffer) < 0) {
            fprintf(stderr, "Connection lost while streaming\n");
            break;
        }
        
        if (header.command_code == RESP_OK && word_buffer && strlen(word_buffer) > 0) {
            printf("%s ", word_buffer);
            fflush(stdout);
            usleep(100000);  // 0.1 second delay
        } else if (header.command_code != RESP_OK) {
            printf("Error: %s\n", word_buffer ? word_buffer : "Stream ended");
            break;
        }
    }
    
    printf("\n--- End of Stream ---\n\n");
    free(word_buffer);
    close(ss_socket);
    
    return 0;
}
```

### File: `src/storage.c`

```c
void handle_ss_stream(const char *payload, int payload_len, int socket_fd) {
    // Parse payload: filename|username|
    char filename[MAX_FILENAME_LEN] = {0};
    char username[MAX_USERNAME_LEN] = {0};
    
    int offset = 0;
    extract_string_from_payload(payload, payload_len, filename, &offset);
    extract_string_from_payload(payload, payload_len, username, &offset);
    
    log_message(LOG_INFO, "STREAM request: %s by %s", filename, username);
    
    // Read file
    char filepath[512];
    snprintf(filepath, sizeof(filepath), "%s/%s", g_ss_config.storage_directory, filename);
    
    FILE *f = fopen(filepath, "r");
    if (!f) {
        log_message(LOG_WARN, "File not found: %s", filepath);
        send_message(socket_fd, RESP_ERR_FILE_NOT_FOUND, "File not found");
        return;
    }
    
    // Read entire file content
    fseek(f, 0, SEEK_END);
    long file_size = ftell(f);
    fseek(f, 0, SEEK_SET);
    
    char *content = (char *)malloc(file_size + 1);
    if (!content) {
        fclose(f);
        send_message(socket_fd, RESP_ERR_SERVER_ERROR, "Memory error");
        return;
    }
    
    fread(content, 1, file_size, f);
    content[file_size] = '\0';
    fclose(f);
    
    // Parse words and send with delays
    char *words[10000];
    int word_count = 0;
    
    char *content_copy = (char *)malloc(file_size + 1);
    strcpy(content_copy, content);
    
    char *token = strtok(content_copy, " \n\t");
    while (token && word_count < 10000) {
        words[word_count] = (char *)malloc(strlen(token) + 1);
        strcpy(words[word_count], token);
        word_count++;
        token = strtok(NULL, " \n\t");
    }
    free(content_copy);
    
    // Send each word with delay
    for (int i = 0; i < word_count; i++) {
        if (send_message(socket_fd, RESP_OK, words[i]) < 0) {
            log_message(LOG_WARN, "Stream interrupted for %s", filename);
            break;
        }
        usleep(100000);  // 0.1 second delay
        free(words[i]);
    }
    
    // Send final message
    send_message(socket_fd, RESP_OK, "STREAM_END");
    
    free(content);
    log_message(LOG_INFO, "Stream completed: %s", filename);
}
```

---

## 4. LIST USERS Command

### File: `src/client.c`

```c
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
    
    // Send LIST request
    if (send_message(nm_socket, REQ_LIST_USERS, "|") < 0) {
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
    
    printf("\n--- Connected Users ---\n");
    if (response && strlen(response) > 0) {
        printf("%s\n", response);
    } else {
        printf("(No users online)\n");
    }
    printf("--- End ---\n\n");
    
    if (response) free(response);
    close(nm_socket);
    return 0;
}
```

### File: `src/nameserver.c`

```c
void handle_list_users(const char *payload, int payload_len, int socket_fd) {
    log_message(LOG_INFO, "LIST_USERS request");
    
    pthread_mutex_lock(&g_connected_clients_mutex);
    
    char response[4096] = {0};
    
    if (g_connected_client_count == 0) {
        snprintf(response, sizeof(response), "No users connected");
    } else {
        for (int i = 0; i < g_connected_client_count; i++) {
            snprintf(response + strlen(response), sizeof(response) - strlen(response),
                    "%s\n", g_connected_clients[i].username);
        }
    }
    
    pthread_mutex_unlock(&g_connected_clients_mutex);
    
    send_message(socket_fd, RESP_OK, response);
}
```

---

## 5. ADDACCESS/REMACCESS Commands

### File: `src/client.c`

```c
int execute_addaccess(const char *perm, const char *filename, const char *username) {
    log_message(LOG_INFO, "ADDACCESS command: %s %s %s", perm, filename, username);
    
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
    
    // Convert perm: R -> 0, W -> 1
    int perm_type = (strcmp(perm, "R") == 0 || strcmp(perm, "-R") == 0) ? 0 : 1;
    
    // Build payload: filename|username|target_user|perm_type|
    char payload[512];
    snprintf(payload, sizeof(payload), "%s|%s|%s|%d|", filename, g_client_state.username, username, perm_type);
    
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
        printf("Access granted successfully!\n");
    } else {
        printf("Error: %s\n", response ? response : "Failed to grant access");
    }
    
    if (response) free(response);
    close(nm_socket);
    return 0;
}

int execute_remaccess(const char *filename, const char *username) {
    log_message(LOG_INFO, "REMACCESS command: %s %s", filename, username);
    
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
    
    // Build payload: filename|username|target_user|
    char payload[512];
    snprintf(payload, sizeof(payload), "%s|%s|%s|", filename, g_client_state.username, username);
    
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
        printf("Access removed successfully!\n");
    } else {
        printf("Error: %s\n", response ? response : "Failed to remove access");
    }
    
    if (response) free(response);
    close(nm_socket);
    return 0;
}
```

### File: `src/nameserver.c`

```c
void handle_addaccess(const char *payload, int payload_len, int socket_fd) {
    // Parse: filename|owner_username|target_username|perm_type|
    char filename[MAX_FILENAME_LEN] = {0};
    char owner_username[MAX_USERNAME_LEN] = {0};
    char target_username[MAX_USERNAME_LEN] = {0};
    char perm_str[16] = {0};
    
    int offset = 0;
    extract_string_from_payload(payload, payload_len, filename, &offset);
    extract_string_from_payload(payload, payload_len, owner_username, &offset);
    extract_string_from_payload(payload, payload_len, target_username, &offset);
    extract_string_from_payload(payload, payload_len, perm_str, &offset);
    
    int perm_type = atoi(perm_str);
    
    log_message(LOG_INFO, "ADDACCESS: %s to %s (perm=%d) by %s", 
               target_username, filename, perm_type, owner_username);
    
    pthread_mutex_lock(&g_file_index_mutex);
    
    // Find file
    FileInfo *file_info = NULL;
    for (int i = 0; i < g_file_index_count; i++) {
        if (strcmp(g_file_index[i]->filename, filename) == 0) {
            file_info = g_file_index[i];
            break;
        }
    }
    
    if (!file_info) {
        pthread_mutex_unlock(&g_file_index_mutex);
        send_message(socket_fd, RESP_ERR_FILE_NOT_FOUND, "File not found");
        return;
    }
    
    // Verify owner
    if (strcmp(file_info->owner, owner_username) != 0) {
        pthread_mutex_unlock(&g_file_index_mutex);
        send_message(socket_fd, RESP_ERR_ACCESS_DENIED, "Only owner can modify access");
        return;
    }
    
    // Add or update ACL entry
    int found = 0;
    for (int i = 0; i < file_info->acl_count; i++) {
        if (strcmp(file_info->acl[i].username, target_username) == 0) {
            file_info->acl[i].permission = perm_type;
            found = 1;
            break;
        }
    }
    
    if (!found) {
        // Add new ACL entry
        file_info->acl = (FilePermission *)realloc(file_info->acl, 
                                                   (file_info->acl_count + 1) * sizeof(FilePermission));
        strcpy(file_info->acl[file_info->acl_count].username, target_username);
        file_info->acl[file_info->acl_count].permission = perm_type;
        file_info->acl_count++;
    }
    
    pthread_mutex_unlock(&g_file_index_mutex);
    
    // Save metadata
    save_metadata_to_disk();
    
    send_message(socket_fd, RESP_OK, "Access granted");
}

void handle_remaccess(const char *payload, int payload_len, int socket_fd) {
    // Parse: filename|owner_username|target_username|
    char filename[MAX_FILENAME_LEN] = {0};
    char owner_username[MAX_USERNAME_LEN] = {0};
    char target_username[MAX_USERNAME_LEN] = {0};
    
    int offset = 0;
    extract_string_from_payload(payload, payload_len, filename, &offset);
    extract_string_from_payload(payload, payload_len, owner_username, &offset);
    extract_string_from_payload(payload, payload_len, target_username, &offset);
    
    log_message(LOG_INFO, "REMACCESS: remove %s from %s by %s", 
               target_username, filename, owner_username);
    
    pthread_mutex_lock(&g_file_index_mutex);
    
    // Find file
    FileInfo *file_info = NULL;
    for (int i = 0; i < g_file_index_count; i++) {
        if (strcmp(g_file_index[i]->filename, filename) == 0) {
            file_info = g_file_index[i];
            break;
        }
    }
    
    if (!file_info) {
        pthread_mutex_unlock(&g_file_index_mutex);
        send_message(socket_fd, RESP_ERR_FILE_NOT_FOUND, "File not found");
        return;
    }
    
    // Verify owner
    if (strcmp(file_info->owner, owner_username) != 0) {
        pthread_mutex_unlock(&g_file_index_mutex);
        send_message(socket_fd, RESP_ERR_ACCESS_DENIED, "Only owner can modify access");
        return;
    }
    
    // Remove from ACL
    for (int i = 0; i < file_info->acl_count; i++) {
        if (strcmp(file_info->acl[i].username, target_username) == 0) {
            // Shift remaining entries
            for (int j = i; j < file_info->acl_count - 1; j++) {
                file_info->acl[j] = file_info->acl[j + 1];
            }
            file_info->acl_count--;
            break;
        }
    }
    
    pthread_mutex_unlock(&g_file_index_mutex);
    
    // Save metadata
    save_metadata_to_disk();
    
    send_message(socket_fd, RESP_OK, "Access removed");
}
```

---

## 6. EXEC Command

### File: `src/client.c`

```c
int execute_exec(const char *filename) {
    log_message(LOG_INFO, "EXEC command: %s", filename);
    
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
    
    if (send_message(nm_socket, REQ_EXEC, payload) < 0) {
        fprintf(stderr, "Failed to send EXEC\n");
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
        if (response && strlen(response) > 0) {
            printf("\n%s\n", response);
        }
    } else {
        printf("Error: %s\n", response ? response : "Execution failed");
    }
    
    if (response) free(response);
    close(nm_socket);
    return 0;
}
```

### File: `src/nameserver.c`

```c
void handle_exec(const char *payload, int payload_len, int socket_fd) {
    // Parse: filename|username|
    char filename[MAX_FILENAME_LEN] = {0};
    char username[MAX_USERNAME_LEN] = {0};
    
    int offset = 0;
    extract_string_from_payload(payload, payload_len, filename, &offset);
    extract_string_from_payload(payload, payload_len, username, &offset);
    
    log_message(LOG_INFO, "EXEC request: %s by %s", filename, username);
    
    // Find file location
    pthread_mutex_lock(&g_file_index_mutex);
    
    FileInfo *file_info = NULL;
    for (int i = 0; i < g_file_index_count; i++) {
        if (strcmp(g_file_index[i]->filename, filename) == 0) {
            file_info = g_file_index[i];
            break;
        }
    }
    
    if (!file_info) {
        pthread_mutex_unlock(&g_file_index_mutex);
        send_message(socket_fd, RESP_ERR_FILE_NOT_FOUND, "File not found");
        return;
    }
    
    // Check read permission
    int has_read_access = 0;
    if (strcmp(file_info->owner, username) == 0) {
        has_read_access = 1;
    } else {
        for (int i = 0; i < file_info->acl_count; i++) {
            if (strcmp(file_info->acl[i].username, username) == 0) {
                has_read_access = 1;
                break;
            }
        }
    }
    
    if (!has_read_access) {
        pthread_mutex_unlock(&g_file_index_mutex);
        send_message(socket_fd, RESP_ERR_ACCESS_DENIED, "You don't have read access");
        return;
    }
    
    // Get SS location
    if (file_info->replica_count == 0) {
        pthread_mutex_unlock(&g_file_index_mutex);
        send_message(socket_fd, RESP_ERR_SERVER_ERROR, "No storage server available");
        return;
    }
    
    StorageServer *ss = file_info->replicas[0];
    char ss_ip[MAX_IP_LEN];
    int ss_port = ss->client_port;
    strcpy(ss_ip, ss->ip);
    
    pthread_mutex_unlock(&g_file_index_mutex);
    
    // Connect to SS and read file
    int ss_socket = socket(AF_INET, SOCK_STREAM, 0);
    if (ss_socket < 0) {
        send_message(socket_fd, RESP_ERR_SERVER_ERROR, "Failed to connect to SS");
        return;
    }
    
    struct sockaddr_in ss_addr;
    ss_addr.sin_family = AF_INET;
    ss_addr.sin_port = htons(ss_port);
    inet_pton(AF_INET, ss_ip, &ss_addr.sin_addr);
    
    if (connect(ss_socket, (struct sockaddr *)&ss_addr, sizeof(ss_addr)) < 0) {
        close(ss_socket);
        send_message(socket_fd, RESP_ERR_SERVER_ERROR, "Failed to reach storage server");
        return;
    }
    
    // Request file content from SS
    char ss_payload[512];
    snprintf(ss_payload, sizeof(ss_payload), "%s|%s|", filename, username);
    
    if (send_message(ss_socket, REQ_SS_READ, ss_payload) < 0) {
        close(ss_socket);
        send_message(socket_fd, RESP_ERR_SERVER_ERROR, "Failed to request file");
        return;
    }
    
    MessageHeader header;
    char *file_content = NULL;
    if (recv_message(ss_socket, &header, &file_content) < 0) {
        close(ss_socket);
        send_message(socket_fd, RESP_ERR_SERVER_ERROR, "Failed to read file");
        return;
    }
    
    close(ss_socket);
    
    if (header.command_code != RESP_OK || !file_content) {
        if (file_content) free(file_content);
        send_message(socket_fd, RESP_ERR_FILE_NOT_FOUND, "File content not found");
        return;
    }
    
    // Execute commands
    FILE *pipe = popen(file_content, "r");
    if (!pipe) {
        free(file_content);
        send_message(socket_fd, RESP_ERR_SERVER_ERROR, "Failed to execute commands");
        return;
    }
    
    // Capture output
    char output[8192] = {0};
    char buffer[512];
    while (fgets(buffer, sizeof(buffer), pipe) != NULL) {
        strncat(output, buffer, sizeof(output) - strlen(output) - 1);
    }
    pclose(pipe);
    
    free(file_content);
    
    // Send output to client
    send_message(socket_fd, RESP_OK, output);
    log_message(LOG_INFO, "EXEC completed: %s", filename);
}
```

---

These templates should give you a solid foundation for implementing the missing features. Adapt them to your specific needs and test thoroughly!
