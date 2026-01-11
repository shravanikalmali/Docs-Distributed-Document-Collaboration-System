//--------------------------------LLM CODE BEGINS------------------------------------------------
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <arpa/inet.h>
#include <pthread.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <time.h>
#include "nameserver.h"
#include "utils.h"

/* ============================================================================
   FORWARD DECLARATIONS
   ============================================================================ */

long query_file_size_from_storage(const char *filename, FileInfo *file_info);
void query_file_stats_from_storage(FileInfo *file_info);
int load_users_from_disk();
int save_user_to_disk(const char *username);

/* ============================================================================
   GLOBAL DATA STRUCTURES AND CONSTANTS
   ============================================================================ */

// Replication factor: how many replicas to create for each file
#define REPLICATION_FACTOR 2  // Create 2 replicas (original + 1 backup)

// User persistence file
#define USER_DB_FILE "nm_users.dat"

pthread_mutex_t g_storage_servers_mutex = PTHREAD_MUTEX_INITIALIZER;
pthread_mutex_t g_connected_clients_mutex = PTHREAD_MUTEX_INITIALIZER;
pthread_mutex_t g_all_users_mutex = PTHREAD_MUTEX_INITIALIZER;
pthread_mutex_t g_file_index_mutex = PTHREAD_MUTEX_INITIALIZER;
pthread_mutex_t g_file_cache_mutex = PTHREAD_MUTEX_INITIALIZER;

StorageServer *g_storage_servers = NULL;  //global storage servver list
int g_storage_server_count = 0;
int g_next_ss_index = 0;  // Round-robin index for storage server selection

Client *g_connected_clients = NULL;
int g_connected_client_count = 0;

// Track all users who have ever registered (for offline user persistence)
char **g_all_users = NULL;
int g_all_users_count = 0;

FileInfo **g_file_index = NULL;
int g_file_index_count = 0;

LRUCache g_file_cache = {.head = NULL, .tail = NULL, .size = 0, .max_size = 100};

FileHashNode *g_file_hash_table[FILE_HASH_TABLE_SIZE] = {NULL};

/* ============================================================================
   NAME SERVER MAIN
   ============================================================================ */

int main(int argc, char *argv[]) {
    int port = 9999;  // Default NM port
    
    if (argc > 1) {
        port = atoi(argv[1]);  //by default port is 9999 but in case user runs something else in argv[1] port will change to that eg. ./nameserver 8080 then port=8080
    }
    
    // Initialize logging
    init_logging("nameserver.log");
    
    log_message(LOG_INFO, "Name Server starting on port %d", port);
    
    // Initialize LRU cache for frequently accessed files
    lru_cache_init(100);  // Cache up to 100 frequently accessed files
    
    // Load registered users from disk
    log_message(LOG_INFO, "Loading registered users from disk...");
    if (load_users_from_disk() == 0) {
        log_message(LOG_INFO, "Users loaded successfully (%d users)", g_all_users_count);
    } else {
        log_message(LOG_WARN, "Failed to load users, starting fresh");
    }
    
    // Load metadata from disk
    log_message(LOG_INFO, "Loading metadata from disk...");
    if (load_metadata_from_disk() == 0) {
        log_message(LOG_INFO, "Metadata loaded successfully (%d files)", g_file_index_count);
    } else {
        log_message(LOG_WARN, "Failed to load metadata, starting fresh");
    }
    
    // Create TCP socket
    int server_socket = socket(AF_INET, SOCK_STREAM, 0);
    if (server_socket < 0) {
        log_message(LOG_ERROR, "Failed to create socket");
        exit(EXIT_FAILURE);
    }
    
    // Set socket options
    int opt = 1;
    if (setsockopt(server_socket, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt)) < 0) {  //SO_REUSEADDR ALLOWS THE server to restart quickly without waiting for the port to be released. Without this, restatring the server immediately might cause "Address alerady in use"
        log_message(LOG_ERROR, "setsockopt failed");
        exit(EXIT_FAILURE);
    }
    
    // Bind socket
    struct sockaddr_in address;
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = INADDR_ANY;
    address.sin_port = htons(port);
    
    if (bind(server_socket, (struct sockaddr *)&address, sizeof(address)) < 0) {  //bind assigns the socket to this IP Port
        log_message(LOG_ERROR, "Failed to bind socket");
        exit(EXIT_FAILURE);
    }
    
    // Listen tells OS "I am ready to accept incoming conections"
    if (listen(server_socket, 20) < 0) {  //20 is the backlog queue size (max number of pending connection requests)
        log_message(LOG_ERROR, "Failed to listen on socket");
        exit(EXIT_FAILURE);
    }
    
    log_message(LOG_INFO, "Name Server listening on port %d", port);
    
    // Accept loop
    while (1) {
        struct sockaddr_in client_address;
        socklen_t client_address_len = sizeof(client_address);
        
        int client_socket = accept(server_socket, 
                                   (struct sockaddr *)&client_address, 
                                   &client_address_len);
        
        if (client_socket < 0) {
            log_message(LOG_WARN, "Failed to accept connection");
            continue;
        }
        
        char client_ip[INET_ADDRSTRLEN];
        inet_ntop(AF_INET, &client_address.sin_addr, client_ip, INET_ADDRSTRLEN);   //converts client's binary IP to human readable format
        int client_port = ntohs(client_address.sin_port);  //converts client's port from network to host order
        
        log_message(LOG_INFO, "New connection from %s:%d", client_ip, client_port);
        
        // Create thread to handle this connection, spawn a thread for each client
        int *client_socket_ptr = (int *)malloc(sizeof(int));
        *client_socket_ptr = client_socket;
        
        pthread_t thread_id;
        if (pthread_create(&thread_id, NULL, handle_nm_connection, client_socket_ptr) != 0) {
            log_message(LOG_ERROR, "Failed to create thread for connection");
            close(client_socket);
            free(client_socket_ptr);
        } else {
            pthread_detach(thread_id);  //means we dont need to pthread_join() later, thread cleans itself up when done
        }
    }
    
    close(server_socket);
    close_logging();
    
    return 0;
}

/* ============================================================================
   CONNECTION HANDLER
   ============================================================================ */

void *handle_nm_connection(void *arg) {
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
    
    // Receive message
    MessageHeader header;
    char *payload = NULL;
    
    if (recv_message(client_socket, &header, &payload) != 0) {
        log_message(LOG_WARN, "Failed to receive message from %s:%d", peer_ip, peer_port);
        close(client_socket);
        if (payload) free(payload);
        return NULL;
    }
    
    log_request("NameServer", peer_ip, peer_port, "N/A", header.command_code, 
                payload ? payload : "");
    
    // Handle request based on command code
    switch (header.command_code) {
        case REQ_REGISTER_SS:
            handle_register_ss(payload, header.payload_length, client_socket);
            break;
        
        case REQ_REGISTER_CLIENT:
            handle_register_client(payload, header.payload_length, client_socket);
            break;
        
        case REQ_VIEW:
            handle_view_files(payload, header.payload_length, client_socket);
            break;
        
        case REQ_READ:
            handle_read_file(payload, header.payload_length, client_socket);
            break;
        
        case REQ_CREATE:
            handle_create_file(payload, header.payload_length, client_socket);
            break;
        
        case REQ_DELETE:
            handle_delete_file(payload, header.payload_length, client_socket);
            break;
        
        case REQ_WRITE_LOCK:
            handle_write_lock(payload, header.payload_length, client_socket);
            break;
        
        case REQ_UNDO:
            handle_undo(payload, header.payload_length, client_socket);
            break;
        
        case REQ_INFO:
            handle_info(payload, header.payload_length, client_socket);
            break;
        
        case REQ_STREAM:
            handle_stream(payload, header.payload_length, client_socket);
            break;
        
        case REQ_LIST_USERS:
            handle_list_users(payload, header.payload_length, client_socket);
            break;
        
        case REQ_ADDACCESS:
            handle_addaccess(payload, header.payload_length, client_socket);
            break;
        
        case REQ_REMACCESS:
            handle_remaccess(payload, header.payload_length, client_socket);
            break;
        
        case REQ_EXEC:
            handle_exec(payload, header.payload_length, client_socket);
            break;

        // Add to handle_nm_connection switch statement
        case REQ_CHECKPOINT:
            handle_checkpoint(payload, header.payload_length, client_socket);
            break;
        case REQ_VIEW_CHECKPOINT:
            handle_view_checkpoint(payload, header.payload_length, client_socket);
            break;
        case REQ_REVERT:
            handle_revert_checkpoint(payload, header.payload_length, client_socket);
            break;
        case REQ_LIST_CHECKPOINTS:
            handle_list_checkpoints(payload, header.payload_length, client_socket);
            break;
        
        default:
            log_message(LOG_WARN, "Unknown command code: %d", header.command_code);
            send_message(client_socket, RESP_ERR_SERVER_ERROR, "Unknown command");
    }
    
    close(client_socket);
    if (payload) free(payload);
    
    return NULL;
}

/* ============================================================================
   REQUEST HANDLERS (STUBS)
   ============================================================================ */

void handle_register_ss(const char *payload, int payload_len, int socket_fd) {
    // Parse payload: ip|nm_port|client_port|file1,file2,...
    char ss_ip[MAX_IP_LEN] = {0};
    int nm_port = 0;
    int client_port = 0;
    char file_list[1024] = {0};
    
    int offset = 0;
    extract_string_from_payload(payload, payload_len, ss_ip, &offset);
    
    char nm_port_str[16] = {0};
    extract_string_from_payload(payload, payload_len, nm_port_str, &offset);
    nm_port = atoi(nm_port_str);
    
    char client_port_str[16] = {0};
    extract_string_from_payload(payload, payload_len, client_port_str, &offset);
    client_port = atoi(client_port_str);
    
    extract_string_from_payload(payload, payload_len, file_list, &offset);
    
    log_message(LOG_INFO, "Storage Server Registration: IP=%s, NM_PORT=%d, CLIENT_PORT=%d",
                ss_ip, nm_port, client_port);
    
    // Create and add storage server
    pthread_mutex_lock(&g_storage_servers_mutex);
    
    // Check if this SS already exists as a placeholder from metadata or is reconnecting
    int ss_index = -1;
    for (int i = 0; i < g_storage_server_count; i++) {
        if (strcmp(g_storage_servers[i].ip, ss_ip) == 0 &&
            g_storage_servers[i].client_port == client_port) {
            ss_index = i;
            break;
        }
    }
    
    StorageServer *new_ss;
    if (ss_index >= 0) {
        // Found existing entry - check if it's a duplicate registration or reconnection
        if (g_storage_servers[ss_index].is_alive) {
            // SS is already alive - this is a duplicate registration attempt
            time_t time_since_last_hb = time(NULL) - g_storage_servers[ss_index].last_heartbeat;
            
            // If last heartbeat was very recent (< 10 seconds), reject as duplicate
            if (time_since_last_hb < 10) {
                log_message(LOG_ERROR, "Duplicate SS registration rejected: %s:%d (client port: %d) - already active (last seen %ld sec ago)",
                           ss_ip, nm_port, client_port, time_since_last_hb);
                pthread_mutex_unlock(&g_storage_servers_mutex);
                send_message(socket_fd, RESP_ERR_SERVER_ERROR, 
                           "Storage Server already registered and active");
                return;
            } else {
                // Stale connection - allow reconnection
                log_message(LOG_INFO, "SS reconnecting after stale connection: %s:%d (last seen %ld sec ago)",
                           ss_ip, client_port, time_since_last_hb);
            }
        } else {
            // Dead SS reconnecting - this is OK
            log_message(LOG_INFO, "Dead SS reconnecting: %s:%d (client port: %d)",
                       ss_ip, nm_port, client_port);
        }
        
        // Update existing entry
        new_ss = &g_storage_servers[ss_index];
        log_message(LOG_INFO, "Updating existing SS entry at index %d", ss_index);
    } else {
        // Create new SS entry
        g_storage_servers = (StorageServer *)realloc(g_storage_servers, 
                                                      (g_storage_server_count + 1) * sizeof(StorageServer));
        ss_index = g_storage_server_count;
        new_ss = &g_storage_servers[ss_index];
        g_storage_server_count++;
        log_message(LOG_INFO, "Creating new SS entry at index %d", ss_index);
    }
    
    // Update/set SS info
    strncpy(new_ss->ip, ss_ip, MAX_IP_LEN - 1);
    new_ss->nm_port = nm_port;
    new_ss->client_port = client_port;
    new_ss->is_alive = 1;
    new_ss->last_heartbeat = time(NULL);
    new_ss->socket_fd = socket_fd;
    
    pthread_mutex_unlock(&g_storage_servers_mutex);
    
    log_message(LOG_INFO, "Storage Server registered: %s:%d (client port: %d) at index %d",
                ss_ip, nm_port, client_port, ss_index);
    
    // Add files to index
    if (strlen(file_list) > 0) {
        pthread_mutex_lock(&g_file_index_mutex);
        
        char file_list_copy[1024];
        strncpy(file_list_copy, file_list, sizeof(file_list_copy) - 1);
        
        char *token = strtok(file_list_copy, ",");
        while (token) {
            // Check if file already exists in index (deduplication)
            int file_exists = 0;
            for (int i = 0; i < g_file_index_count; i++) {
                if (strcmp(g_file_index[i]->filename, token) == 0) {
                    file_exists = 1;
                    log_message(LOG_WARN, "File already indexed: %s (skipping duplicate from SS registration)", token);
                    break;
                }
            }
            
            if (!file_exists) {
                // Create FileInfo for this file
                FileInfo *file_info = (FileInfo *)malloc(sizeof(FileInfo));
                memset(file_info, 0, sizeof(FileInfo));
                
                strncpy(file_info->filename, token, MAX_FILENAME_LEN - 1);
                strcpy(file_info->owner, "system");
                file_info->replica_count = 1;
                file_info->replica_indices = (int *)malloc(sizeof(int));
                file_info->replica_indices[0] = g_storage_server_count - 1;  // Store index of the SS we just added
                
                g_file_index = (FileInfo **)realloc(g_file_index, 
                                                   (g_file_index_count + 1) * sizeof(FileInfo *));
                g_file_index[g_file_index_count] = file_info;
                add_file_to_hash_table(file_info);  // Add to hashtable for O(1) lookup
                g_file_index_count++;
                
                log_message(LOG_INFO, "File indexed: %s on SS %s:%d", 
                           token, ss_ip, client_port);
            }
            
            token = strtok(NULL, ",");
        }
        
        pthread_mutex_unlock(&g_file_index_mutex);
    }
    
    // Send response
    send_message(socket_fd, RESP_OK, "Storage Server registered successfully");
}

void handle_register_client(const char *payload, int payload_len, int socket_fd) {
    // Parse payload: username
    char username[MAX_USERNAME_LEN] = {0};
    int offset = 0;
    extract_string_from_payload(payload, payload_len, username, &offset);
    
    log_message(LOG_INFO, "Client Registration: USERNAME=%s", username);
    
    // Add to all_users list if not already present (for offline user persistence)
    pthread_mutex_lock(&g_all_users_mutex);
    
    int user_exists = 0;
    for (int i = 0; i < g_all_users_count; i++) {
        if (strcmp(g_all_users[i], username) == 0) {
            user_exists = 1;
            break;
        }
    }
    
    if (!user_exists) {
        g_all_users = (char **)realloc(g_all_users, (g_all_users_count + 1) * sizeof(char *));
        g_all_users[g_all_users_count] = (char *)malloc(MAX_USERNAME_LEN);
        strncpy(g_all_users[g_all_users_count], username, MAX_USERNAME_LEN - 1);
        g_all_users[g_all_users_count][MAX_USERNAME_LEN - 1] = '\0';
        g_all_users_count++;
        
        // Persist new user to disk immediately
        if (save_user_to_disk(username) == 0) {
            log_message(LOG_INFO, "New user registered and persisted: %s", username);
        } else {
            log_message(LOG_WARN, "User registered but failed to persist: %s", username);
        }
    } else {
        log_message(LOG_DEBUG, "User already registered: %s", username);
    }
    
    pthread_mutex_unlock(&g_all_users_mutex);
    
    // Add client
    pthread_mutex_lock(&g_connected_clients_mutex);
    
    g_connected_clients = (Client *)realloc(g_connected_clients, 
                                            (g_connected_client_count + 1) * sizeof(Client));
    
    Client *new_client = &g_connected_clients[g_connected_client_count];
    strncpy(new_client->username, username, MAX_USERNAME_LEN - 1);
    new_client->connected_time = time(NULL);
    new_client->socket_fd = socket_fd;
    
    g_connected_client_count++;
    
    pthread_mutex_unlock(&g_connected_clients_mutex);
    
    log_message(LOG_INFO, "Client registered: %s (Total clients: %d)", 
                username, g_connected_client_count);
    
    // Send response
    send_message(socket_fd, RESP_OK, "Client registered successfully");
}

void handle_view_files(const char *payload, int payload_len, int socket_fd) {
    // Parse payload: username| or username|-l| for long format
    char username[MAX_USERNAME_LEN] = {0};
    char option[16] = {0};
    
    int offset = 0;
    extract_string_from_payload(payload, payload_len, username, &offset);
    extract_string_from_payload(payload, payload_len, option, &offset);
    
    // Check if 'l' flag is present (handles -l, -al, -la)
    int long_format = (strstr(option, "l") != NULL) ? 1 : 0;
    int show_all = (strstr(option, "a") != NULL) ? 1 : 0;
    
    log_message(LOG_INFO, "VIEW request from user: %s (long=%d, all=%d)", username, long_format, show_all);
    
    pthread_mutex_lock(&g_file_index_mutex);
    
    // Update file statistics from storage servers (lazy update)
    pthread_mutex_lock(&g_storage_servers_mutex);
    for (int i = 0; i < g_file_index_count; i++) {
        FileInfo *fi = g_file_index[i];
        query_file_stats_from_storage(fi);
    }
    pthread_mutex_unlock(&g_storage_servers_mutex);
    
    // Build response with list of accessible files
    char response[8192] = {0};
    int response_len = 0;
    
    if (long_format) {
        // Print table header with separator line
        response_len += snprintf(response + response_len, sizeof(response) - response_len,
                                "---------------------------------------------------------\n");
        response_len += snprintf(response + response_len, sizeof(response) - response_len,
                                "| %-12s | %-5s | %-5s | %-16s | %-5s |\n", 
                                "Filename", "Words", "Chars", "Last Access Time", "Owner");
        response_len += snprintf(response + response_len, sizeof(response) - response_len,
                                "|--------------|-------|-------|------------------|-------|\n");
    }
    
    for (int i = 0; i < g_file_index_count; i++) {
        FileInfo *fi = g_file_index[i];
        
        // Check if user has access (owner or in ACL)
        int has_access = 0;
        if (strcmp(fi->owner, username) == 0) {
            has_access = 1;
        } else {
            for (int j = 0; j < fi->acl_count; j++) {
                if (strcmp(fi->acl[j].username, username) == 0) {
                    has_access = 1;
                    break;
                }
            }
        }
        
        // If not showing all files, skip files without access
        if (!show_all && !has_access) continue;
        
        if (long_format) {
            char time_str[32] = "N/A";
            if (fi->last_accessed > 0) {
                time_t t = fi->last_accessed;
                struct tm *tm_info = localtime(&t);
                strftime(time_str, sizeof(time_str), "%Y-%m-%d %H:%M", tm_info);
            }
            response_len += snprintf(response + response_len, sizeof(response) - response_len,
                                    "| %-12s | %5d | %5d | %-16s | %-5s |\n",
                                    fi->filename, fi->word_count, fi->char_count, time_str, fi->owner);
        } else {
            response_len += snprintf(response + response_len, sizeof(response) - response_len,
                                    "%s\n", fi->filename);
        }
    }
    
    if (long_format) {
        response_len += snprintf(response + response_len, sizeof(response) - response_len,
                                "---------------------------------------------------------\n");
    }
    
    if (response_len == 0) {
        snprintf(response, sizeof(response), "(No files accessible)");
    }
    
    pthread_mutex_unlock(&g_file_index_mutex);
    
    log_message(LOG_INFO, "VIEW list generated for user: %s", username);
    send_message(socket_fd, RESP_OK, response);
}

void handle_read_file(const char *payload, int payload_len, int socket_fd) {
    // Parse payload: filename|username|
    char filename[MAX_FILENAME_LEN] = {0};
    char username[MAX_USERNAME_LEN] = {0};
    
    int offset = 0;
    extract_string_from_payload(payload, payload_len, filename, &offset);
    extract_string_from_payload(payload, payload_len, username, &offset);
    
    log_message(LOG_INFO, "READ request: filename=%s, user=%s", filename, username);
    
    // Look up file in index
    pthread_mutex_lock(&g_file_index_mutex);
    
    FileInfo *file_info = find_file_by_name_hashtable(filename);
    
    if (!file_info) {
        pthread_mutex_unlock(&g_file_index_mutex);
        log_message(LOG_WARN, "File not found: %s", filename);
        send_message(socket_fd, RESP_ERR_FILE_NOT_FOUND, "File not found");
        return;
    }
    
    // Check read permission - check locally without releasing mutex to avoid data race
    // Owner always has read access
    int has_read_access = 0;
    if (strcmp(file_info->owner, username) == 0) {
        has_read_access = 1;
    } else {
        // Check ACL for read access
        for (int i = 0; i < file_info->acl_count; i++) {
            if (strcmp(file_info->acl[i].username, username) == 0) {
                // User found in ACL - check if they have read or write access
                if (file_info->acl[i].permission == PERM_READ || 
                    file_info->acl[i].permission == PERM_WRITE) {
                    has_read_access = 1;
                    break;
                }
            }
        }
    }
    
    if (!has_read_access) {
        pthread_mutex_unlock(&g_file_index_mutex);
        log_message(LOG_WARN, "READ access denied for user %s to file %s", username, filename);
        send_message(socket_fd, RESP_ERR_ACCESS_DENIED, "Read access denied");
        return;
    }
    
    // Get the first SS that has this file
    if (file_info->replica_count == 0) {
        pthread_mutex_unlock(&g_file_index_mutex);
        log_message(LOG_ERROR, "File has no replicas: %s", filename);
        send_message(socket_fd, RESP_ERR_SERVER_ERROR, "No replicas available");
        return;
    }
    
    int ss_index = file_info->replica_indices[0];
    if (ss_index < 0 || ss_index >= g_storage_server_count) {
        pthread_mutex_unlock(&g_file_index_mutex);
        log_message(LOG_ERROR, "Invalid replica index: %d", ss_index);
        send_message(socket_fd, RESP_ERR_SERVER_ERROR, "Storage server unavailable");
        return;
    }
    
    StorageServer *ss = &g_storage_servers[ss_index];
    
    // Update last accessed metadata
    file_info->last_accessed = time(NULL);
    strncpy(file_info->last_accessed_by, username, MAX_USERNAME_LEN - 1);
    
    pthread_mutex_unlock(&g_file_index_mutex);
    
    // Format response payload: ss_ip|ss_client_port|
    char response_payload[256];
    snprintf(response_payload, sizeof(response_payload), "%s|%d|", ss->ip, ss->client_port);
    
    log_message(LOG_INFO, "Sending READ response: %s (SS at %s:%d)", 
               filename, ss->ip, ss->client_port);
    
    // Send success response with SS connection info
    send_message(socket_fd, RESP_OK, response_payload);
}

/* ============================================================================
   ACCESS CONTROL HELPER FUNCTIONS
   ============================================================================ */

/**
 * user_has_read_access: Check if a user can read a file
 * Owner always has read access. Non-owners need PERM_READ in ACL.
 */
int user_has_read_access(const char *username, const char *filename) {
    if (!username || !filename) {
        return 0;  // Invalid input
    }
    
    pthread_mutex_lock(&g_file_index_mutex);
    
    FileInfo *file_info = find_file_by_name_hashtable(filename);
    
    if (!file_info) {
        pthread_mutex_unlock(&g_file_index_mutex);
        return 0;  // File not found
    }
    
    // Owner always has read access
    if (strcmp(file_info->owner, username) == 0) {
        pthread_mutex_unlock(&g_file_index_mutex);
        return 1;
    }
    
    // Check ACL for read permission
    for (int i = 0; i < file_info->acl_count; i++) {
        if (strcmp(file_info->acl[i].username, username) == 0) {
            // User found in ACL - check if they have read or write access
            if (file_info->acl[i].permission == PERM_READ || 
                file_info->acl[i].permission == PERM_WRITE) {
                pthread_mutex_unlock(&g_file_index_mutex);
                return 1;
            }
        }
    }
    
    pthread_mutex_unlock(&g_file_index_mutex);
    return 0;  // No permission found
}

/**
 * user_has_write_access: Check if a user can write to a file
 * Owner always has write access. Non-owners need PERM_WRITE in ACL.
 */
int user_has_write_access(const char *username, const char *filename) {
    if (!username || !filename) {
        return 0;  // Invalid input
    }
    
    pthread_mutex_lock(&g_file_index_mutex);
    
    FileInfo *file_info = find_file_by_name_hashtable(filename);
    
    if (!file_info) {
        pthread_mutex_unlock(&g_file_index_mutex);
        return 0;  // File not found
    }
    
    // Owner always has write access
    if (strcmp(file_info->owner, username) == 0) {
        pthread_mutex_unlock(&g_file_index_mutex);
        return 1;
    }
    
    // Check ACL for write permission
    for (int i = 0; i < file_info->acl_count; i++) {
        if (strcmp(file_info->acl[i].username, username) == 0) {
            // User found in ACL - only write permission grants write access
            if (file_info->acl[i].permission == PERM_WRITE) {
                pthread_mutex_unlock(&g_file_index_mutex);
                return 1;
            }
        }
    }
    
    pthread_mutex_unlock(&g_file_index_mutex);
    return 0;  // No write permission found
}

/* ============================================================================
   HASHTABLE HELPER FUNCTIONS (for O(1) file lookup)
   ============================================================================ */

/**
 * hash_filename: DJB2 hash function for filename
 * Returns: hash index in range [0, FILE_HASH_TABLE_SIZE)
 */
unsigned long hash_filename(const char *filename) {
    if (!filename) return 0;
    
    unsigned long hash = 5381;
    int c;
    while ((c = *filename++)) {
        hash = ((hash << 5) + hash) + c;  // hash * 33 + c
    }
    return hash % FILE_HASH_TABLE_SIZE;
}

/**
 * add_file_to_hash_table: Add FileInfo to hashtable (collision chain)
 * Thread-safe: Caller must hold g_file_index_mutex
 */
void add_file_to_hash_table(FileInfo *file_info) {
    if (!file_info) return;
    
    unsigned long idx = hash_filename(file_info->filename);
    
    FileHashNode *node = (FileHashNode *)malloc(sizeof(FileHashNode));
    if (!node) {
        log_message(LOG_ERROR, "Failed to allocate memory for hash node");
        return;
    }
    
    node->info = file_info;
    node->next = g_file_hash_table[idx];
    g_file_hash_table[idx] = node;
    
    log_message(LOG_DEBUG, "Added file to hash table: %s (index=%lu)", file_info->filename, idx);
}

/**
 * find_file_by_name_hashtable: Look up file in hashtable (O(1) average case)
 * Thread-safe: Caller must hold g_file_index_mutex
 */
FileInfo *find_file_by_name_hashtable(const char *filename) {
    if (!filename) return NULL;
    
    unsigned long idx = hash_filename(filename);
    FileHashNode *curr = g_file_hash_table[idx];
    
    while (curr) {
        if (strcmp(curr->info->filename, filename) == 0) {
            log_message(LOG_DEBUG, "Found file in hash table: %s", filename);
            return curr->info;
        }
        curr = curr->next;
    }
    
    log_message(LOG_DEBUG, "File not found in hash table: %s", filename);
    return NULL;
}

/**
 * remove_file_from_hash_table: Remove FileInfo from hashtable
 * Thread-safe: Caller must hold g_file_index_mutex
 */
void remove_file_from_hash_table(const char *filename) {
    if (!filename) return;
    
    unsigned long idx = hash_filename(filename);
    FileHashNode *curr = g_file_hash_table[idx];
    FileHashNode *prev = NULL;
    
    while (curr) {
        if (strcmp(curr->info->filename, filename) == 0) {
            // Found it - remove from chain
            if (prev) {
                prev->next = curr->next;
            } else {
                g_file_hash_table[idx] = curr->next;
            }
            free(curr);
            log_message(LOG_DEBUG, "Removed file from hash table: %s", filename);
            return;
        }
        prev = curr;
        curr = curr->next;
    }
    
    log_message(LOG_DEBUG, "File not found in hash table for removal: %s", filename);
}

/* ============================================================================
   LRU CACHE IMPLEMENTATION
   ============================================================================ */

/**
 * lru_cache_init: Initialize LRU cache with maximum size
 * Creates an empty doubly-linked list for tracking access recency
 */
void lru_cache_init(int max_size) {
    pthread_mutex_lock(&g_file_cache_mutex);
    
    g_file_cache.head = NULL;
    g_file_cache.tail = NULL;
    g_file_cache.size = 0;
    g_file_cache.max_size = max_size;
    
    log_message(LOG_INFO, "LRU cache initialized with max_size=%d", max_size);
    
    pthread_mutex_unlock(&g_file_cache_mutex);
}

/**
 * lru_cache_put: Add or update a FileInfo in the LRU cache
 * If cache is full, evicts least recently used (tail) entry
 * Moving entry to head marks it as most recently used
 * Thread-safe: Uses g_file_cache_mutex
 */
void lru_cache_put(const char *filename, FileInfo *file_info) {
    if (!filename || !file_info) return;
    
    pthread_mutex_lock(&g_file_cache_mutex);
    
    // Check if filename already in cache
    CacheNode *curr = g_file_cache.head;
    while (curr) {
        if (strcmp(curr->filename, filename) == 0) {
            // Found - move to head (most recently used)
            if (curr != g_file_cache.head) {
                // Remove from current position
                if (curr->prev) {
                    curr->prev->next = curr->next;
                } else {
                    g_file_cache.head = curr->next;
                }
                
                if (curr->next) {
                    curr->next->prev = curr->prev;
                } else {
                    g_file_cache.tail = curr->prev;
                }
                
                // Insert at head
                curr->prev = NULL;
                curr->next = g_file_cache.head;
                if (g_file_cache.head) {
                    g_file_cache.head->prev = curr;
                }
                g_file_cache.head = curr;
            }
            
            // Update file_info and access time
            curr->file_info = file_info;
            curr->access_time = time(NULL);
            
            log_message(LOG_DEBUG, "LRU cache updated (moved to head): %s", filename);
            pthread_mutex_unlock(&g_file_cache_mutex);
            return;
        }
        curr = curr->next;
    }
    
    // Not in cache - add new entry
    CacheNode *new_node = (CacheNode *)malloc(sizeof(CacheNode));
    if (!new_node) {
        log_message(LOG_ERROR, "LRU cache: malloc failed for new node");
        pthread_mutex_unlock(&g_file_cache_mutex);
        return;
    }
    
    strncpy(new_node->filename, filename, MAX_FILENAME_LEN - 1);
    new_node->filename[MAX_FILENAME_LEN - 1] = '\0';
    new_node->file_info = file_info;
    new_node->access_time = time(NULL);
    new_node->prev = NULL;
    new_node->next = g_file_cache.head;
    
    // Insert at head
    if (g_file_cache.head) {
        g_file_cache.head->prev = new_node;
    }
    g_file_cache.head = new_node;
    
    // If this is first node, also set tail
    if (!g_file_cache.tail) {
        g_file_cache.tail = new_node;
    }
    
    g_file_cache.size++;
    
    // If cache exceeds max_size, evict least recently used (tail)
    if (g_file_cache.size > g_file_cache.max_size) {
        if (g_file_cache.tail) {
            CacheNode *to_evict = g_file_cache.tail;
            g_file_cache.tail = to_evict->prev;
            
            if (g_file_cache.tail) {
                g_file_cache.tail->next = NULL;
            } else {
                g_file_cache.head = NULL;
            }
            
            log_message(LOG_DEBUG, "LRU cache evicted: %s", to_evict->filename);
            free(to_evict);
            g_file_cache.size--;
        }
    }
    
    log_message(LOG_DEBUG, "LRU cache added: %s (size=%d/%d)", filename, g_file_cache.size, g_file_cache.max_size);
    
    pthread_mutex_unlock(&g_file_cache_mutex);
}

/**
 * lru_cache_get: Retrieve FileInfo from cache if present
 * Moves accessed entry to head (marks as most recently used)
 * Returns NULL if not in cache
 * Thread-safe: Uses g_file_cache_mutex
 */
FileInfo *lru_cache_get(const char *filename) {
    if (!filename) return NULL;
    
    pthread_mutex_lock(&g_file_cache_mutex);
    
    CacheNode *curr = g_file_cache.head;
    while (curr) {
        if (strcmp(curr->filename, filename) == 0) {
            // Found - move to head if not already there
            if (curr != g_file_cache.head) {
                // Remove from current position
                if (curr->prev) {
                    curr->prev->next = curr->next;
                } else {
                    g_file_cache.head = curr->next;
                }
                
                if (curr->next) {
                    curr->next->prev = curr->prev;
                } else {
                    g_file_cache.tail = curr->prev;
                }
                
                // Insert at head
                curr->prev = NULL;
                curr->next = g_file_cache.head;
                if (g_file_cache.head) {
                    g_file_cache.head->prev = curr;
                }
                g_file_cache.head = curr;
            }
            
            curr->access_time = time(NULL);
            FileInfo *result = curr->file_info;
            
            log_message(LOG_DEBUG, "LRU cache HIT: %s", filename);
            pthread_mutex_unlock(&g_file_cache_mutex);
            return result;
        }
        curr = curr->next;
    }
    
    log_message(LOG_DEBUG, "LRU cache MISS: %s", filename);
    pthread_mutex_unlock(&g_file_cache_mutex);
    return NULL;
}

/**
 * lru_cache_cleanup: Free all entries in LRU cache
 * Traverses from head to tail and frees each node
 * Thread-safe: Uses g_file_cache_mutex
 */
void lru_cache_cleanup() {
    pthread_mutex_lock(&g_file_cache_mutex);
    
    CacheNode *curr = g_file_cache.head;
    while (curr) {
        CacheNode *next = curr->next;
        free(curr);
        curr = next;
    }
    
    g_file_cache.head = NULL;
    g_file_cache.tail = NULL;
    g_file_cache.size = 0;
    
    log_message(LOG_INFO, "LRU cache cleaned up");
    
    pthread_mutex_unlock(&g_file_cache_mutex);
}

/* ============================================================================
   HELPER: Find next available storage server
   ============================================================================
   
   This function implements Option 1: Dynamic Server Availability Detection.
   It tries to connect to servers in round-robin order, but skips any that
   are marked as unavailable. If a server fails to connect, it's marked
   dead. This allows the system to work with just 1 storage server, or
   multiple, and gracefully handle server failures.
*/
int get_next_available_storage_server() {
    if (g_storage_server_count == 0) {
        return -1;
    }
    
    // Try up to all servers (iterate through the ring once)
    int attempts = 0;
    int max_attempts = g_storage_server_count;
    
    while (attempts < max_attempts) {
        int ss_index = g_next_ss_index;
        g_next_ss_index = (g_next_ss_index + 1) % g_storage_server_count;
        
        StorageServer *ss = &g_storage_servers[ss_index];
        
        // Skip if marked dead
        if (!ss->is_alive) {
            log_message(LOG_WARN, "Skipping dead SS at index %d: %s:%d", 
                       ss_index, ss->ip, ss->client_port);
            attempts++;
            continue;
        }
        
        // Try to connect and verify it's alive
        int test_socket = socket(AF_INET, SOCK_STREAM, 0);
        if (test_socket < 0) {
            log_message(LOG_ERROR, "Failed to create test socket for SS health check");
            attempts++;
            continue;
        }
        
        struct sockaddr_in ss_addr;
        ss_addr.sin_family = AF_INET;
        ss_addr.sin_port = htons(ss->client_port);
        
        if (inet_pton(AF_INET, ss->ip, &ss_addr.sin_addr) <= 0) {
            log_message(LOG_WARN, "Invalid SS IP for health check: %s", ss->ip);
            close(test_socket);
            ss->is_alive = 0;
            attempts++;
            continue;
        }
        
        // Set connection timeout to 2 seconds
        struct timeval tv;
        tv.tv_sec = 2;
        tv.tv_usec = 0;
        setsockopt(test_socket, SOL_SOCKET, SO_RCVTIMEO, (const char*)&tv, sizeof tv);
        setsockopt(test_socket, SOL_SOCKET, SO_SNDTIMEO, (const char*)&tv, sizeof tv);
        
        if (connect(test_socket, (struct sockaddr *)&ss_addr, sizeof(ss_addr)) < 0) {
            log_message(LOG_WARN, "SS health check failed for index %d: %s:%d (marking dead)", 
                       ss_index, ss->ip, ss->client_port);
            close(test_socket);
            ss->is_alive = 0;
            attempts++;
            continue;
        }
        
        close(test_socket);
        log_message(LOG_INFO, "Selected available SS index=%d: %s:%d", 
                   ss_index, ss->ip, ss->client_port);
        return ss_index;
    }
    
    log_message(LOG_ERROR, "No available Storage Servers found after checking all %d servers", 
               g_storage_server_count);
    return -1;
}

/* ============================================================================
   HELPER: Query file size from storage server
   ============================================================================ */

/**
 * query_file_size_from_storage: Query file size from storage server
 * Returns file size in bytes, or -1 on error
 * Uses the first replica's storage server to query size
 */
long query_file_size_from_storage(const char *filename, FileInfo *file_info) {
    if (!file_info || file_info->replica_count == 0) {
        log_message(LOG_ERROR, "Cannot query file size: no replicas available");
        return -1;
    }
    
    // Use first replica to query size
    int ss_index = file_info->replica_indices[0];
    if (ss_index < 0 || ss_index >= g_storage_server_count) {
        log_message(LOG_ERROR, "Invalid replica index: %d", ss_index);
        return -1;
    }
    
    StorageServer *ss = &g_storage_servers[ss_index];
    
    // Create connection to SS
    int ss_socket = socket(AF_INET, SOCK_STREAM, 0);
    if (ss_socket < 0) {
        log_message(LOG_ERROR, "Failed to create socket for size query");
        return -1;
    }
    
    struct sockaddr_in ss_addr;
    ss_addr.sin_family = AF_INET;
    ss_addr.sin_port = htons(ss->client_port);
    
    if (inet_pton(AF_INET, ss->ip, &ss_addr.sin_addr) <= 0) {
        log_message(LOG_ERROR, "Invalid SS IP for size query: %s", ss->ip);
        close(ss_socket);
        return -1;
    }
    
    if (connect(ss_socket, (struct sockaddr *)&ss_addr, sizeof(ss_addr)) < 0) {
        log_message(LOG_ERROR, "Failed to connect to SS for size query: %s:%d", ss->ip, ss->client_port);
        close(ss_socket);
        return -1;
    }
    
    // Send READ request to SS to get file size
    // We'll use a simple approach: send SS_READ and parse the response size
    char ss_payload[512];
    snprintf(ss_payload, sizeof(ss_payload), "%s|", filename);
    
    if (send_message(ss_socket, REQ_SS_READ, ss_payload) < 0) {
        log_message(LOG_WARN, "Failed to send READ request for size query");
        close(ss_socket);
        return -1;
    }
    
    // Receive response from SS
    MessageHeader ss_header;
    char *ss_response = NULL;
    if (recv_message(ss_socket, &ss_header, &ss_response) < 0) {
        log_message(LOG_WARN, "Failed to receive READ response for size query");
        close(ss_socket);
        if (ss_response) free(ss_response);
        return -1;
    }
    
    close(ss_socket);
    
    if (ss_header.command_code != RESP_OK) {
        log_message(LOG_WARN, "SS error on size query: code=%d", ss_header.command_code);
        if (ss_response) free(ss_response);
        return -1;
    }
    
    // The file size is the payload_length
    long file_size = ss_header.payload_length;
    
    if (ss_response) free(ss_response);
    
    log_message(LOG_INFO, "Queried file size for %s: %ld bytes", filename, file_size);
    return file_size;
}

/**
 * Query file statistics (size, word count, char count) from storage server
 */
void query_file_stats_from_storage(FileInfo *file_info) {
    if (!file_info || file_info->replica_count == 0) {
        return;
    }
    
    // Use first replica
    int ss_index = file_info->replica_indices[0];
    if (ss_index < 0 || ss_index >= g_storage_server_count) {
        return;
    }
    
    StorageServer *ss = &g_storage_servers[ss_index];
    
    // Create connection
    int ss_socket = socket(AF_INET, SOCK_STREAM, 0);
    if (ss_socket < 0) {
        return;
    }
    
    struct sockaddr_in ss_addr;
    ss_addr.sin_family = AF_INET;
    ss_addr.sin_port = htons(ss->client_port);
    
    if (inet_pton(AF_INET, ss->ip, &ss_addr.sin_addr) <= 0) {
        close(ss_socket);
        return;
    }
    
    if (connect(ss_socket, (struct sockaddr *)&ss_addr, sizeof(ss_addr)) < 0) {
        close(ss_socket);
        return;
    }
    
    // Send READ request
    char ss_payload[512];
    snprintf(ss_payload, sizeof(ss_payload), "%s|", file_info->filename);
    
    if (send_message(ss_socket, REQ_SS_READ, ss_payload) < 0) {
        close(ss_socket);
        return;
    }
    
    // Receive response
    MessageHeader ss_header;
    char *ss_response = NULL;
    if (recv_message(ss_socket, &ss_header, &ss_response) < 0) {
        close(ss_socket);
        if (ss_response) free(ss_response);
        return;
    }
    
    close(ss_socket);
    
    if (ss_header.command_code != RESP_OK || !ss_response) {
        if (ss_response) free(ss_response);
        return;
    }
    
    // Calculate statistics from file content
    file_info->file_size_bytes = ss_header.payload_length;
    file_info->char_count = ss_header.payload_length; // Character count = file size
    
    // Calculate word count
    int word_count = 0;
    int in_word = 0;
    for (int i = 0; i < ss_header.payload_length; i++) {
        if (ss_response[i] == ' ' || ss_response[i] == '\n' || ss_response[i] == '\t' || ss_response[i] == '\r') {
            in_word = 0;
        } else {
            if (!in_word) {
                word_count++;
                in_word = 1;
            }
        }
    }
    file_info->word_count = word_count;
    
    free(ss_response);
    
    log_message(LOG_DEBUG, "Queried stats for %s: size=%d, words=%d, chars=%d", 
                file_info->filename, file_info->file_size_bytes, file_info->word_count, file_info->char_count);
}

/* ============================================================================
   REPLICATION HELPER: Create file on multiple replicas
   ============================================================================ */

/**
 * create_file_with_replicas: Create file on REPLICATION_FACTOR storage servers
 * Returns the number of successful replicas, or -1 on failure
 * Fills replica_indices array with SS indices where file was created
 */
int create_file_with_replicas(const char *filename, const char *username, 
                               int *replica_indices, int *replica_count) {
    *replica_count = 0;
    
    // Try to create on REPLICATION_FACTOR different storage servers
    for (int attempt = 0; attempt < REPLICATION_FACTOR && *replica_count < REPLICATION_FACTOR; attempt++) {
        int ss_index = get_next_available_storage_server();
        
        if (ss_index < 0) {
            log_message(LOG_WARN, "Could not find available SS for replica %d of %s", 
                       *replica_count + 1, filename);
            break;
        }
        
        // Check if we've already created on this SS
        int already_created = 0;
        for (int i = 0; i < *replica_count; i++) {
            if (replica_indices[i] == ss_index) {
                already_created = 1;
                break;
            }
        }
        
        if (already_created) {
            continue;  // Try next SS
        }
        
        // Create connection to this SS
        int ss_socket = socket(AF_INET, SOCK_STREAM, 0);
        if (ss_socket < 0) {
            log_message(LOG_WARN, "Failed to create socket for replica %d", *replica_count + 1);
            continue;
        }
        
        StorageServer *ss = &g_storage_servers[ss_index];
        struct sockaddr_in ss_addr;
        ss_addr.sin_family = AF_INET;
        ss_addr.sin_port = htons(ss->client_port);
        
        if (inet_pton(AF_INET, ss->ip, &ss_addr.sin_addr) <= 0) {
            log_message(LOG_WARN, "Invalid SS IP: %s", ss->ip);
            close(ss_socket);
            continue;
        }
        
        if (connect(ss_socket, (struct sockaddr *)&ss_addr, sizeof(ss_addr)) < 0) {
            log_message(LOG_WARN, "Failed to connect to SS for replica %d: %s:%d", 
                       *replica_count + 1, ss->ip, ss->client_port);
            close(ss_socket);
            continue;
        }
        
        // Send CREATE request to SS
        char ss_payload[512];
        snprintf(ss_payload, sizeof(ss_payload), "%s|%s|", filename, username);
        
        if (send_message(ss_socket, REQ_SS_CREATE, ss_payload) < 0) {
            log_message(LOG_WARN, "Failed to send CREATE to SS for replica %d", *replica_count + 1);
            close(ss_socket);
            continue;
        }
        
        // Receive response from SS
        MessageHeader ss_header;
        char *ss_response = NULL;
        if (recv_message(ss_socket, &ss_header, &ss_response) < 0) {
            log_message(LOG_WARN, "Failed to receive response from SS for replica %d", *replica_count + 1);
            close(ss_socket);
            if (ss_response) free(ss_response);
            continue;
        }
        
        close(ss_socket);
        
        if (ss_header.command_code != RESP_OK) {
            log_message(LOG_WARN, "SS rejected CREATE for replica %d: %s", 
                       *replica_count + 1, ss_response ? ss_response : "");
            if (ss_response) free(ss_response);
            continue;
        }
        
        if (ss_response) free(ss_response);
        
        // Successfully created on this SS
        replica_indices[*replica_count] = ss_index;
        (*replica_count)++;
        
        log_message(LOG_INFO, "Created file %s on SS replica %d (index=%d): %s:%d", 
                   filename, *replica_count, ss_index, ss->ip, ss->client_port);
    }
    
    if (*replica_count == 0) {
        log_message(LOG_ERROR, "Failed to create file on any replica");
        return -1;
    }
    
    log_message(LOG_INFO, "File %s created successfully on %d replicas", filename, *replica_count);
    return *replica_count;
}

void handle_create_file(const char *payload, int payload_len, int socket_fd) {
    // Parse payload: filename|username|
    char filename[MAX_FILENAME_LEN] = {0};
    char username[MAX_USERNAME_LEN] = {0};
    
    int offset = 0;
    extract_string_from_payload(payload, payload_len, filename, &offset);
    extract_string_from_payload(payload, payload_len, username, &offset);
    
    log_message(LOG_INFO, "CREATE request: filename=%s, user=%s", filename, username);
    
    // Check if file already exists (with extended lock to prevent race condition)
    pthread_mutex_lock(&g_file_index_mutex);
    
    FileInfo *existing = find_file_by_name_hashtable(filename);
    if (existing != NULL) {
        pthread_mutex_unlock(&g_file_index_mutex);
        log_message(LOG_WARN, "File already exists: %s", filename);
        send_message(socket_fd, RESP_ERR_FILE_EXISTS, "File already exists");
        return;
    }
    
    // Create placeholder entry immediately to prevent concurrent CREATE race
    // This will be populated with full metadata after successful SS creation
    FileInfo *placeholder = (FileInfo *)malloc(sizeof(FileInfo));
    memset(placeholder, 0, sizeof(FileInfo));
    strncpy(placeholder->filename, filename, MAX_FILENAME_LEN - 1);
    strncpy(placeholder->owner, username, MAX_USERNAME_LEN - 1);
    placeholder->created_at = time(NULL);
    placeholder->replica_count = 0;  // Mark as incomplete
    
    // Add placeholder to index (prevents concurrent CREATE of same file)
    g_file_index = (FileInfo **)realloc(g_file_index, 
                                       (g_file_index_count + 1) * sizeof(FileInfo *));
    g_file_index[g_file_index_count] = placeholder;
    add_file_to_hash_table(placeholder);
    g_file_index_count++;
    
    pthread_mutex_unlock(&g_file_index_mutex);
    
    // Create file on multiple replicas for resilience
    pthread_mutex_lock(&g_storage_servers_mutex);
    
    int replica_indices[REPLICATION_FACTOR];
    int replica_count = 0;
    
    int result = create_file_with_replicas(filename, username, replica_indices, &replica_count);
    
    pthread_mutex_unlock(&g_storage_servers_mutex);
    
    if (result < 0) {
        log_message(LOG_ERROR, "Failed to create file on any replica");
        
        // Remove placeholder entry on failure
        pthread_mutex_lock(&g_file_index_mutex);
        for (int i = 0; i < g_file_index_count; i++) {
            if (g_file_index[i] == placeholder) {
                // Remove from hashtable
                remove_file_from_hash_table(filename);
                
                // Free the placeholder
                free(placeholder);
                
                // Shift array elements down
                for (int j = i; j < g_file_index_count - 1; j++) {
                    g_file_index[j] = g_file_index[j + 1];
                }
                g_file_index_count--;
                break;
            }
        }
        pthread_mutex_unlock(&g_file_index_mutex);
        
        send_message(socket_fd, RESP_ERR_SERVER_ERROR, "Failed to create file");
        return;
    }
    
    // Populate placeholder with full file information
    pthread_mutex_lock(&g_file_index_mutex);
    
    // Update placeholder with complete metadata
    placeholder->last_modified = placeholder->created_at;
    placeholder->last_accessed = placeholder->created_at;
    strncpy(placeholder->last_accessed_by, username, MAX_USERNAME_LEN - 1);
    
    // Set up ACL (owner has RW access, but is stored separately, not in ACL array)
    // ACL array will only contain OTHER users who have been granted access
    placeholder->acl = NULL;
    placeholder->acl_count = 0;
    
    // Set up replicas from successful creates
    placeholder->replica_indices = (int *)malloc(replica_count * sizeof(int));
    memcpy(placeholder->replica_indices, replica_indices, replica_count * sizeof(int));
    placeholder->replica_count = replica_count;
    
    // Release file index mutex before querying storage (avoid deadlock)
    pthread_mutex_unlock(&g_file_index_mutex);
    
    // Query initial file size from storage server (no mutex conflict now)
    pthread_mutex_lock(&g_storage_servers_mutex);
    long file_size = query_file_size_from_storage(filename, placeholder);
    pthread_mutex_unlock(&g_storage_servers_mutex);
    
    if (file_size >= 0) {
        placeholder->file_size_bytes = (int)file_size;
    } else {
        placeholder->file_size_bytes = 0;  // Default to 0 if query fails
    }
    
    log_message(LOG_INFO, "File indexed: %s owner=%s replicas=%d size=%d bytes", 
               filename, username, replica_count, placeholder->file_size_bytes);
    
    // Save metadata to disk
    save_metadata_to_disk();
    
    // Send success response to client
    send_message(socket_fd, RESP_OK, "File created successfully");
}

void handle_delete_file(const char *payload, int payload_len, int socket_fd) {
    // Parse payload: filename|username|
    char filename[MAX_FILENAME_LEN] = {0};
    char username[MAX_USERNAME_LEN] = {0};
    
    int offset = 0;
    extract_string_from_payload(payload, payload_len, filename, &offset);
    extract_string_from_payload(payload, payload_len, username, &offset);
    
    log_message(LOG_INFO, "DELETE request: filename=%s, user=%s", filename, username);
    
    // Look up file in index
    pthread_mutex_lock(&g_file_index_mutex);
    
    FileInfo *file_info = NULL;
    int file_index = -1;
    for (int i = 0; i < g_file_index_count; i++) {
        if (strcmp(g_file_index[i]->filename, filename) == 0) {
            file_info = g_file_index[i];
            file_index = i;
            break;
        }
    }
    
    if (!file_info) {
        pthread_mutex_unlock(&g_file_index_mutex);
        log_message(LOG_WARN, "File not found: %s", filename);
        send_message(socket_fd, RESP_ERR_FILE_NOT_FOUND, "File not found");
        return;
    }
    
    // Check ownership - only owner can delete
    if (strcmp(file_info->owner, username) != 0) {
        pthread_mutex_unlock(&g_file_index_mutex);
        log_message(LOG_WARN, "DELETE denied: %s is not owner of %s", username, filename);
        send_message(socket_fd, RESP_ERR_ACCESS_DENIED, "Only owner can delete file");
        return;
    }
    
    // Get the Storage Server(s) that have this file
    if (file_info->replica_count == 0) {
        pthread_mutex_unlock(&g_file_index_mutex);
        log_message(LOG_ERROR, "File has no replicas: %s", filename);
        send_message(socket_fd, RESP_ERR_SERVER_ERROR, "No replicas available");
        return;
    }
    
    // Delete from all replicas
    int successful_deletes = 0;
    for (int r = 0; r < file_info->replica_count; r++) {
        int ss_index = file_info->replica_indices[r];
        if (ss_index < 0 || ss_index >= g_storage_server_count) {
            log_message(LOG_WARN, "Invalid replica index %d, skipping deletion", ss_index);
            continue;
        }
        
        StorageServer *ss = &g_storage_servers[ss_index];
        
        // Build payload for SS deletion: filename|
        char ss_payload[512];
        snprintf(ss_payload, sizeof(ss_payload), "%s|", filename);
        
        // Connect to Storage Server and request deletion
        int ss_socket = socket(AF_INET, SOCK_STREAM, 0);
        if (ss_socket < 0) {
            log_message(LOG_WARN, "Failed to create socket for SS %d deletion", r);
            continue;
        }
        
        struct sockaddr_in ss_addr;
        ss_addr.sin_family = AF_INET;
        ss_addr.sin_port = htons(ss->client_port);
        inet_pton(AF_INET, ss->ip, &ss_addr.sin_addr);
        
        if (connect(ss_socket, (struct sockaddr *)&ss_addr, sizeof(ss_addr)) < 0) {
            log_message(LOG_WARN, "Failed to connect to SS %d (%s:%d) for delete", 
                       r, ss->ip, ss->client_port);
            close(ss_socket);
            continue;
        }
        
        // Send delete request to SS
        if (send_message(ss_socket, REQ_SS_DELETE, ss_payload) < 0) {
            log_message(LOG_WARN, "Failed to send delete request to SS %d", r);
            close(ss_socket);
            continue;
        }
        
        // Receive response from SS
        MessageHeader header;
        char *ss_response = NULL;
        if (recv_message(ss_socket, &header, &ss_response) < 0) {
            log_message(LOG_WARN, "Failed to receive delete response from SS %d", r);
            close(ss_socket);
            if (ss_response) free(ss_response);
            continue;
        }
        
        close(ss_socket);
        
        if (header.command_code != RESP_OK) {
            log_message(LOG_WARN, "SS %d failed to delete file: %s", r, ss_response ? ss_response : "Unknown error");
            if (ss_response) free(ss_response);
            continue;
        }
        
        if (ss_response) free(ss_response);
        
        successful_deletes++;
        log_message(LOG_INFO, "File deleted from replica %d (%s:%d)", r, ss->ip, ss->client_port);
    }
    
    pthread_mutex_unlock(&g_file_index_mutex);
    
    if (successful_deletes == 0) {
        log_message(LOG_ERROR, "Failed to delete file from any replica");
        send_message(socket_fd, RESP_ERR_SERVER_ERROR, "Failed to delete file from storage servers");
        return;
    }
    
    // Remove from file_index
    pthread_mutex_lock(&g_file_index_mutex);
    
    // Need to find file_index again since we released the lock
    file_index = -1;
    for (int i = 0; i < g_file_index_count; i++) {
        if (strcmp(g_file_index[i]->filename, filename) == 0) {
            file_info = g_file_index[i];
            file_index = i;
            break;
        }
    }
    
    if (file_index < 0) {
        pthread_mutex_unlock(&g_file_index_mutex);
        log_message(LOG_WARN, "File disappeared during deletion: %s", filename);
        send_message(socket_fd, RESP_OK, "File deleted from storage servers");
        return;
    }
    
    // Free ACL entries
    if (file_info->acl) {
        free(file_info->acl);
    }
    
    // Free replica indices
    if (file_info->replica_indices) {
        free(file_info->replica_indices);
    }
    
    // Free the FileInfo
    free(file_info);
    
    // Remove from hashtable
    remove_file_from_hash_table(filename);
    
    // Remove from array
    for (int i = file_index; i < g_file_index_count - 1; i++) {
        g_file_index[i] = g_file_index[i + 1];
    }
    g_file_index_count--;
    
    pthread_mutex_unlock(&g_file_index_mutex);
    
    // Save metadata to disk
    save_metadata_to_disk();
    
    log_message(LOG_INFO, "File deleted: %s", filename);
    send_message(socket_fd, RESP_OK, "File deleted successfully");
}

void handle_write_lock(const char *payload, int payload_len, int socket_fd) {
    printf("NM_DEBUG: WRITE_LOCK request received\n");
    fflush(stdout);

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
    printf("NM_DEBUG: Parsed - file=%s, user=%s, sentence=%d\n", filename, username, sentence_index);  // ADD THIS
    fflush(stdout);
    
    // Look up file in index
    pthread_mutex_lock(&g_file_index_mutex);
    printf("NM_DEBUG: Searching for file in index...\n");  // ADD THIS
    fflush(stdout);
    
    FileInfo *file_info = find_file_by_name_hashtable(filename);
    
    if (!file_info) {
        pthread_mutex_unlock(&g_file_index_mutex);
        log_message(LOG_WARN, "File not found: %s", filename);
        printf("NM_DEBUG: ERROR - File not found: %s\n", filename);  // ADD THIS
        fflush(stdout);
        send_message(socket_fd, RESP_ERR_FILE_NOT_FOUND, "File not found");
        return;
    }
    printf("NM_DEBUG: File found - owner=%s, replicas=%d\n", file_info->owner, file_info->replica_count);  // ADD THIS
    fflush(stdout);

    // Check write permission - check locally without releasing mutex to avoid data race
    // Owner always has write access
    int has_write_access = 0;
    if (strcmp(file_info->owner, username) == 0) {
        has_write_access = 1;
    } else {
        // Check ACL for write permission
        for (int i = 0; i < file_info->acl_count; i++) {
            if (strcmp(file_info->acl[i].username, username) == 0) {
                if (file_info->acl[i].permission == PERM_WRITE) {
                    has_write_access = 1;
                    break;
                }
            }
        }
    }
    
    if (!has_write_access) {
        pthread_mutex_unlock(&g_file_index_mutex);
        log_message(LOG_WARN, "WRITE access denied for user %s to file %s", username, filename);
        printf("NM_DEBUG: ERROR - WRITE access denied for user %s\n", username);  // ADD THIS
        fflush(stdout);
        send_message(socket_fd, RESP_ERR_WRITE_PERMISSION_DENIED, "Write access denied");
        return;
    }
    
    printf("NM_DEBUG: Checking permissions...\n");  // ADD THIS
    fflush(stdout);

    // Get the first SS that has this file
    if (file_info->replica_count == 0) {
        pthread_mutex_unlock(&g_file_index_mutex);
        log_message(LOG_ERROR, "File has no replicas: %s", filename);
        printf("NM_DEBUG: ERROR - File has no replicas: %s\n", filename);  // ADD THIS
        fflush(stdout);
        send_message(socket_fd, RESP_ERR_SERVER_ERROR, "No replicas available");
        return;
    }
    
    int ss_index = file_info->replica_indices[0];
    if (ss_index < 0 || ss_index >= g_storage_server_count) {
        pthread_mutex_unlock(&g_file_index_mutex);
        log_message(LOG_ERROR, "Invalid replica index: %d", ss_index);
        send_message(socket_fd, RESP_ERR_SERVER_ERROR, "Storage server unavailable");
        return;
    }
    
    StorageServer *ss = &g_storage_servers[ss_index];
    printf("NM_DEBUG: Selected SS - IP=%s, client_port=%d\n", ss->ip, ss->client_port);  // ADD THIS
    fflush(stdout);
    
    // Update last modified metadata
    file_info->last_modified = time(NULL);
    
    pthread_mutex_unlock(&g_file_index_mutex);
    
    // Format response payload: ss_ip|ss_client_port|
    char response_payload[256];
    snprintf(response_payload, sizeof(response_payload), "%s|%d|", ss->ip, ss->client_port);
    
    log_message(LOG_INFO, "WRITE_LOCK granted: returning SS %s:%d", ss->ip, ss->client_port);
    printf("NM_DEBUG: WRITE_LOCK granted - sending SS info: %s:%d\n", ss->ip, ss->client_port);  // ADD THIS
    fflush(stdout);
    send_message(socket_fd, RESP_OK, response_payload);
    printf("NM_DEBUG: WRITE_LOCK request completed successfully\n");  // ADD THIS
    fflush(stdout);

}


void handle_undo(const char *payload, int payload_len, int socket_fd) {
    // Parse payload: filename|username|
    char filename[MAX_FILENAME_LEN] = {0};
    char username[MAX_USERNAME_LEN] = {0};
    
    int offset = 0;
    extract_string_from_payload(payload, payload_len, filename, &offset);
    extract_string_from_payload(payload, payload_len, username, &offset);
    
    log_message(LOG_INFO, "UNDO request: filename=%s, user=%s", filename, username);
    
    // Look up file in index
    pthread_mutex_lock(&g_file_index_mutex);
    
    FileInfo *file_info = find_file_by_name_hashtable(filename);
    
    if (!file_info) {
        pthread_mutex_unlock(&g_file_index_mutex);
        log_message(LOG_WARN, "File not found for UNDO: %s", filename);
        send_message(socket_fd, RESP_ERR_FILE_NOT_FOUND, "File not found");
        return;
    }
    
    // Check write permission - user must have write access or be owner
    int has_write_access = 0;
    if (strcmp(file_info->owner, username) == 0) {
        has_write_access = 1;  // Owner always has write
    } else {
        // Check ACL
        for (int i = 0; i < file_info->acl_count; i++) {
            if (strcmp(file_info->acl[i].username, username) == 0 && 
                file_info->acl[i].permission == PERM_WRITE) {
                has_write_access = 1;
                break;
            }
        }
    }
    
    if (!has_write_access) {
        pthread_mutex_unlock(&g_file_index_mutex);
        log_message(LOG_WARN, "UNDO denied: %s does not have write access to %s", username, filename);
        send_message(socket_fd, RESP_ERR_ACCESS_DENIED, "You don't have write access");
        return;
    }
    
    // Get the Storage Server that has this file
    if (file_info->replica_count == 0) {
        pthread_mutex_unlock(&g_file_index_mutex);
        log_message(LOG_ERROR, "File has no replicas: %s", filename);
        send_message(socket_fd, RESP_ERR_SERVER_ERROR, "No replicas available");
        return;
    }
    
    int ss_index = file_info->replica_indices[0];
    if (ss_index < 0 || ss_index >= g_storage_server_count) {
        pthread_mutex_unlock(&g_file_index_mutex);
        log_message(LOG_ERROR, "Invalid replica index: %d", ss_index);
        send_message(socket_fd, RESP_ERR_SERVER_ERROR, "Storage server unavailable");
        return;
    }
    
    StorageServer *ss = &g_storage_servers[ss_index];
    char ss_ip[MAX_IP_LEN];
    int ss_port = ss->client_port;
    strncpy(ss_ip, ss->ip, MAX_IP_LEN - 1);
    
    pthread_mutex_unlock(&g_file_index_mutex);
    
    // Return SS info to client so it can connect directly
    char response_payload[256];
    snprintf(response_payload, sizeof(response_payload), "%s|%d|", ss_ip, ss_port);
    
    log_message(LOG_INFO, "UNDO: returning SS %s:%d to client", ss_ip, ss_port);
    send_message(socket_fd, RESP_OK, response_payload);
}

void handle_info(const char *payload, int payload_len, int socket_fd) {
    // Parse payload: filename|
    char filename[MAX_FILENAME_LEN] = {0};
    int offset = 0;
    extract_string_from_payload(payload, payload_len, filename, &offset);
    
    log_message(LOG_INFO, "INFO request for: %s", filename);
    
    pthread_mutex_lock(&g_file_index_mutex);
    
    FileInfo *file_info = find_file_by_name_hashtable(filename);
    
    if (!file_info) {
        pthread_mutex_unlock(&g_file_index_mutex);
        log_message(LOG_WARN, "File not found for INFO: %s", filename);
        send_message(socket_fd, RESP_ERR_FILE_NOT_FOUND, "File not found");
        return;
    }
    
    // Update file size from storage server (lazy update)
    pthread_mutex_lock(&g_storage_servers_mutex);
    long file_size = query_file_size_from_storage(filename, file_info);
    pthread_mutex_unlock(&g_storage_servers_mutex);
    
    if (file_size >= 0) {
        file_info->file_size_bytes = (int)file_size;
    }
    
    // Format response with file info
    char response[2048] = {0};
    char acl_str[1024] = {0};
    char created_str[64] = {0};
    char modified_str[64] = {0};
    char accessed_str[64] = {0};
    
    // Format dates as human-readable strings
    struct tm *created_tm = localtime(&file_info->created_at);
    strftime(created_str, sizeof(created_str), "%Y-%m-%d %H:%M", created_tm);
    
    struct tm *modified_tm = localtime(&file_info->last_modified);
    strftime(modified_str, sizeof(modified_str), "%Y-%m-%d %H:%M", modified_tm);
    
    struct tm *accessed_tm = localtime(&file_info->last_accessed);
    strftime(accessed_str, sizeof(accessed_str), "%Y-%m-%d %H:%M", accessed_tm);
    
    // Build ACL string with owner always included
    snprintf(acl_str, sizeof(acl_str), "%s (RW)", file_info->owner);
    
    // Add other ACL entries
    for (int i = 0; i < file_info->acl_count; i++) {
        char perm_str[16];
        if (file_info->acl[i].permission == PERM_WRITE) {
            snprintf(perm_str, sizeof(perm_str), "RW");
        } else {
            snprintf(perm_str, sizeof(perm_str), "R");
        }
        snprintf(acl_str + strlen(acl_str), sizeof(acl_str) - strlen(acl_str), 
                ", %s (%s)", file_info->acl[i].username, perm_str);
    }
    
    snprintf(response, sizeof(response),
            "File: %s\nOwner: %s\nCreated: %s\nLast Modified: %s\nSize: %d bytes\n"
            "Access: %s\nLast Accessed: %s by %s",
            file_info->filename, file_info->owner, created_str, modified_str,
            file_info->file_size_bytes, acl_str, accessed_str, file_info->last_accessed_by);
    
    pthread_mutex_unlock(&g_file_index_mutex);
    
    log_message(LOG_INFO, "INFO retrieved for: %s (size: %d bytes)", filename, file_info->file_size_bytes);
    send_message(socket_fd, RESP_OK, response);
}

void handle_stream(const char *payload, int payload_len, int socket_fd) {
    // Parse payload: filename|username|
    char filename[MAX_FILENAME_LEN] = {0};
    char username[MAX_USERNAME_LEN] = {0};
    
    int offset = 0;
    extract_string_from_payload(payload, payload_len, filename, &offset);
    extract_string_from_payload(payload, payload_len, username, &offset);
    
    log_message(LOG_INFO, "STREAM request: filename=%s, user=%s", filename, username);
    
    // Look up file in index
    pthread_mutex_lock(&g_file_index_mutex);
    
    FileInfo *file_info = find_file_by_name_hashtable(filename);
    
    if (!file_info) {
        pthread_mutex_unlock(&g_file_index_mutex);
        log_message(LOG_WARN, "File not found for STREAM: %s", filename);
        send_message(socket_fd, RESP_ERR_FILE_NOT_FOUND, "File not found");
        return;
    }
    
    // Check read permissions (owner can always read)
    int has_read_access = 0;
    if (strcmp(file_info->owner, username) == 0) {
        has_read_access = 1;
    } else {
        // Check ACL for read access
        for (int i = 0; i < file_info->acl_count; i++) {
            if (strcmp(file_info->acl[i].username, username) == 0) {
                // READ or WRITE permission allows reading
                has_read_access = 1;
                break;
            }
        }
    }
    
    if (!has_read_access) {
        pthread_mutex_unlock(&g_file_index_mutex);
        log_message(LOG_WARN, "STREAM access denied for %s: %s", username, filename);
        send_message(socket_fd, RESP_ERR_ACCESS_DENIED, "Access denied");
        return;
    }
    
    // Get SS info
    if (file_info->replica_count == 0) {
        pthread_mutex_unlock(&g_file_index_mutex);
        log_message(LOG_ERROR, "File has no replicas: %s", filename);
        send_message(socket_fd, RESP_ERR_SERVER_ERROR, "No replicas available");
        return;
    }
    
    int ss_index = file_info->replica_indices[0];
    if (ss_index < 0 || ss_index >= g_storage_server_count) {
        pthread_mutex_unlock(&g_file_index_mutex);
        log_message(LOG_ERROR, "Invalid replica index: %d", ss_index);
        send_message(socket_fd, RESP_ERR_SERVER_ERROR, "Storage server unavailable");
        return;
    }
    
    StorageServer *ss = &g_storage_servers[ss_index];
    char ss_location[256];
    snprintf(ss_location, sizeof(ss_location), "%s:%d", ss->ip, ss->client_port);
    
    pthread_mutex_unlock(&g_file_index_mutex);
    
    log_message(LOG_INFO, "Sending STREAM response: %s (SS at %s)", filename, ss_location);
    send_message(socket_fd, RESP_OK, ss_location);
}

void handle_list_users(const char *payload __attribute__((unused)), int payload_len __attribute__((unused)), int socket_fd) {
    log_message(LOG_INFO, "LIST users request");
    
    pthread_mutex_lock(&g_all_users_mutex);
    
    // Build response with list of all registered users (offline user persistence)
    char response[4096] = {0};
    int response_len = 0;
    
    response_len += snprintf(response + response_len, sizeof(response) - response_len,
                            "Registered Users (including offline):\n");
    response_len += snprintf(response + response_len, sizeof(response) - response_len,
                            "%-20s %-10s\n", "USERNAME", "STATUS");
    response_len += snprintf(response + response_len, sizeof(response) - response_len,
                            "%-20s %-10s\n", 
                            "--------------------", 
                            "----------");
    
    for (int i = 0; i < g_all_users_count; i++) {
        char *username = g_all_users[i];
        
        // Check if user is currently connected
        pthread_mutex_lock(&g_connected_clients_mutex);
        int is_online = 0;
        for (int j = 0; j < g_connected_client_count; j++) {
            if (strcmp(g_connected_clients[j].username, username) == 0) {
                is_online = 1;
                break;
            }
        }
        pthread_mutex_unlock(&g_connected_clients_mutex);
        
        response_len += snprintf(response + response_len, sizeof(response) - response_len,
                                "%-20s %-10s\n", username, is_online ? "online" : "offline");
    }
    
    if (g_all_users_count == 0) {
        snprintf(response, sizeof(response), "No registered users");
    }
    
    pthread_mutex_unlock(&g_all_users_mutex);
    
    log_message(LOG_INFO, "LIST generated %d users", g_all_users_count);
    send_message(socket_fd, RESP_OK, response);
}

void handle_addaccess(const char *payload, int payload_len, int socket_fd) {
    // Parse payload: perm_type|filename|username_to_add|requesting_username|
    // perm_type: "R" for read, "W" for write
    char perm_type[16] = {0};
    char filename[MAX_FILENAME_LEN] = {0};
    char username_to_add[MAX_USERNAME_LEN] = {0};
    char requesting_username[MAX_USERNAME_LEN] = {0};
    
    int offset = 0;
    extract_string_from_payload(payload, payload_len, perm_type, &offset);
    extract_string_from_payload(payload, payload_len, filename, &offset);
    extract_string_from_payload(payload, payload_len, username_to_add, &offset);
    extract_string_from_payload(payload, payload_len, requesting_username, &offset);
    
    // Handle both "W"/"R" and "-W"/"-R" formats
    int perm = PERM_READ;  // default
    if (perm_type[0] == '-') {
        // "-W" or "-R" format
        perm = (perm_type[1] == 'W') ? PERM_WRITE : PERM_READ;
    } else {
        // "W" or "R" format
        perm = (perm_type[0] == 'W') ? PERM_WRITE : PERM_READ;
    }
    
    log_message(LOG_INFO, "ADDACCESS request: file=%s, user=%s, perm=%s by %s", 
               filename, username_to_add, perm_type, requesting_username);
    
    // Look up file and verify ownership
    pthread_mutex_lock(&g_file_index_mutex);
    
    FileInfo *file_info = find_file_by_name_hashtable(filename);
    
    if (!file_info) {
        pthread_mutex_unlock(&g_file_index_mutex);
        log_message(LOG_WARN, "File not found: %s", filename);
        send_message(socket_fd, RESP_ERR_FILE_NOT_FOUND, "File not found");
        return;
    }
    
    // Only owner can grant access
    if (strcmp(file_info->owner, requesting_username) != 0) {
        pthread_mutex_unlock(&g_file_index_mutex);
        log_message(LOG_WARN, "ADDACCESS denied: %s is not owner of %s", requesting_username, filename);
        send_message(socket_fd, RESP_ERR_ACCESS_DENIED, "Only owner can grant access");
        return;
    }
    
    // Check if user already has this permission
    for (int i = 0; i < file_info->acl_count; i++) {
        if (strcmp(file_info->acl[i].username, username_to_add) == 0) {
            if (file_info->acl[i].permission == perm) {
                pthread_mutex_unlock(&g_file_index_mutex);
                log_message(LOG_INFO, "User already has this permission: %s on %s", username_to_add, filename);
                send_message(socket_fd, RESP_OK, "Permission already granted");
                return;
            }
            // Update permission
            file_info->acl[i].permission = perm;
            pthread_mutex_unlock(&g_file_index_mutex);
            log_message(LOG_INFO, "Access updated: %s now has %s on %s", username_to_add, perm_type, filename);
            send_message(socket_fd, RESP_OK, "Access updated");
            return;
        }
    }
    
    // Add new permission
    FilePermission *new_acl = (FilePermission *)realloc(file_info->acl, 
                                                        (file_info->acl_count + 1) * sizeof(FilePermission));
    if (!new_acl) {
        pthread_mutex_unlock(&g_file_index_mutex);
        log_message(LOG_ERROR, "Failed to allocate ACL memory");
        send_message(socket_fd, RESP_ERR_SERVER_ERROR, "Server error");
        return;
    }
    
    file_info->acl = new_acl;
    strncpy(file_info->acl[file_info->acl_count].username, username_to_add, MAX_USERNAME_LEN - 1);
    file_info->acl[file_info->acl_count].permission = perm;
    file_info->acl_count++;
    
    pthread_mutex_unlock(&g_file_index_mutex);
    
    // Save metadata to disk
    save_metadata_to_disk();
    
    log_message(LOG_INFO, "Access granted: %s now has %s on %s", username_to_add, perm_type, filename);
    send_message(socket_fd, RESP_OK, "Access granted successfully");
}

void handle_remaccess(const char *payload, int payload_len, int socket_fd) {
    // Parse payload: filename|username_to_remove|requesting_username|
    char filename[MAX_FILENAME_LEN] = {0};
    char username_to_remove[MAX_USERNAME_LEN] = {0};
    char requesting_username[MAX_USERNAME_LEN] = {0};
    
    int offset = 0;
    extract_string_from_payload(payload, payload_len, filename, &offset);
    extract_string_from_payload(payload, payload_len, username_to_remove, &offset);
    extract_string_from_payload(payload, payload_len, requesting_username, &offset);
    
    log_message(LOG_INFO, "REMACCESS request: file=%s, user=%s removed by %s", 
               filename, username_to_remove, requesting_username);
    
    // Look up file and verify ownership
    pthread_mutex_lock(&g_file_index_mutex);
    
    FileInfo *file_info = find_file_by_name_hashtable(filename);
    
    if (!file_info) {
        pthread_mutex_unlock(&g_file_index_mutex);
        log_message(LOG_WARN, "File not found: %s", filename);
        send_message(socket_fd, RESP_ERR_FILE_NOT_FOUND, "File not found");
        return;
    }
    
    // Only owner can revoke access
    if (strcmp(file_info->owner, requesting_username) != 0) {
        pthread_mutex_unlock(&g_file_index_mutex);
        log_message(LOG_WARN, "REMACCESS denied: %s is not owner of %s", requesting_username, filename);
        send_message(socket_fd, RESP_ERR_ACCESS_DENIED, "Only owner can revoke access");
        return;
    }
    
    // Prevent owner from revoking their own access
    if (strcmp(username_to_remove, file_info->owner) == 0) {
        pthread_mutex_unlock(&g_file_index_mutex);
        log_message(LOG_WARN, "REMACCESS denied: cannot revoke owner's access for %s", filename);
        send_message(socket_fd, RESP_ERR_ACCESS_DENIED, 
                    "Cannot revoke owner's access. Owner always has full permissions.");
        return;
    }
    
    // Find and remove the user from ACL
    int found = 0;
    for (int i = 0; i < file_info->acl_count; i++) {
        if (strcmp(file_info->acl[i].username, username_to_remove) == 0) {
            // Remove by shifting array
            for (int j = i; j < file_info->acl_count - 1; j++) {
                file_info->acl[j] = file_info->acl[j + 1];
            }
            file_info->acl_count--;
            found = 1;
            break;
        }
    }
    
    pthread_mutex_unlock(&g_file_index_mutex);
    
    if (!found) {
        log_message(LOG_INFO, "User not in ACL: %s for %s", username_to_remove, filename);
        send_message(socket_fd, RESP_OK, "User not in access list");
        return;
    }
    
    // Save metadata to disk
    save_metadata_to_disk();
    
    log_message(LOG_INFO, "Access revoked: %s no longer has access to %s", username_to_remove, filename);
    send_message(socket_fd, RESP_OK, "Access revoked successfully");
}

void handle_exec(const char *payload, int payload_len, int socket_fd) {
    // Parse payload: filename|username|
    char filename[MAX_FILENAME_LEN] = {0};
    char username[MAX_USERNAME_LEN] = {0};
    
    int offset = 0;
    extract_string_from_payload(payload, payload_len, filename, &offset);
    extract_string_from_payload(payload, payload_len, username, &offset);
    
    log_message(LOG_INFO, "EXEC request: filename=%s, user=%s", filename, username);
    
    // Look up file in index
    pthread_mutex_lock(&g_file_index_mutex);
    
    FileInfo *file_info = find_file_by_name_hashtable(filename);
    
    if (!file_info) {
        pthread_mutex_unlock(&g_file_index_mutex);
        log_message(LOG_WARN, "File not found for EXEC: %s", filename);
        send_message(socket_fd, RESP_ERR_FILE_NOT_FOUND, "File not found");
        return;
    }
    
    // Check read permissions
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
        log_message(LOG_WARN, "EXEC access denied for %s: %s", username, filename);
        send_message(socket_fd, RESP_ERR_ACCESS_DENIED, "Access denied");
        return;
    }
    
    // Check replica count
    if (file_info->replica_count == 0) {
        pthread_mutex_unlock(&g_file_index_mutex);
        log_message(LOG_ERROR, "File has no replicas: %s", filename);
        send_message(socket_fd, RESP_ERR_SERVER_ERROR, "No replicas available");
        return;
    }
    
    int ss_index = file_info->replica_indices[0];
    if (ss_index < 0 || ss_index >= g_storage_server_count) {
        pthread_mutex_unlock(&g_file_index_mutex);
        log_message(LOG_ERROR, "Invalid replica index: %d", ss_index);
        send_message(socket_fd, RESP_ERR_SERVER_ERROR, "Storage server unavailable");
        return;
    }
    
    StorageServer *ss = &g_storage_servers[ss_index];
    pthread_mutex_unlock(&g_file_index_mutex);
    
    log_message(LOG_DEBUG, "EXEC: Found file, connecting to SS %s:%d", ss->ip, ss->client_port);
    
    // Connect to SS as a client to get file content
    int ss_socket = socket(AF_INET, SOCK_STREAM, 0);
    if (ss_socket < 0) {
        log_message(LOG_ERROR, "Failed to create socket for SS connection");
        send_message(socket_fd, RESP_ERR_SERVER_ERROR, "Internal error");
        return;
    }
    
    // === ADD TIMEOUT PROTECTION ===
    struct timeval timeout;
    timeout.tv_sec = 5;  // 5 second timeout
    timeout.tv_usec = 0;
    setsockopt(ss_socket, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout));
    setsockopt(ss_socket, SOL_SOCKET, SO_SNDTIMEO, &timeout, sizeof(timeout));
    
    log_message(LOG_DEBUG, "EXEC: Socket created with timeout");
    
    struct sockaddr_in ss_addr;
    ss_addr.sin_family = AF_INET;
    ss_addr.sin_port = htons(ss->client_port);
    
    if (inet_pton(AF_INET, ss->ip, &ss_addr.sin_addr) <= 0) {
        log_message(LOG_ERROR, "Invalid SS IP: %s", ss->ip);
        close(ss_socket);
        send_message(socket_fd, RESP_ERR_SERVER_ERROR, "Internal error");
        return;
    }
    
    if (connect(ss_socket, (struct sockaddr *)&ss_addr, sizeof(ss_addr)) < 0) {
        log_message(LOG_ERROR, "Failed to connect to SS for EXEC");
        close(ss_socket);
        send_message(socket_fd, RESP_ERR_SERVER_ERROR, "Storage Server unavailable");
        return;
    }
    
    log_message(LOG_INFO, "Connected to SS for EXEC file download");
    
    // Send SS_READ request to get file content
    char ss_payload[512];
    snprintf(ss_payload, sizeof(ss_payload), "%s|%s|", filename, username);
    
    log_message(LOG_DEBUG, "EXEC: Sending READ request to SS");
    
    if (send_message(ss_socket, REQ_SS_READ, ss_payload) < 0) {
        log_message(LOG_ERROR, "Failed to send READ to SS for EXEC");
        close(ss_socket);
        send_message(socket_fd, RESP_ERR_SERVER_ERROR, "Storage Server error");
        return;
    }
    
    log_message(LOG_DEBUG, "EXEC: READ request sent, waiting for response...");
    
    // === IMPROVED FILE CONTENT READING ===
    char file_buffer[65536] = {0};
    int buffer_len = 0;
    char recv_buf[4096];
    int n;
    int total_received = 0;
    
    // First, try to receive using the protocol (message header + payload)
    MessageHeader header;
    char *protocol_response = NULL;
    
    log_message(LOG_DEBUG, "EXEC: Attempting protocol-based receive...");
    
    if (recv_message(ss_socket, &header, &protocol_response) == 0) {
        // Successfully received via protocol
        log_message(LOG_DEBUG, "EXEC: Received via protocol, payload_len=%d", header.payload_length);
        
        if (header.command_code == RESP_OK && protocol_response) {
            buffer_len = header.payload_length;
            if (buffer_len < sizeof(file_buffer)) {
                memcpy(file_buffer, protocol_response, buffer_len);
                file_buffer[buffer_len] = '\0';
                log_message(LOG_DEBUG, "EXEC: Copied %d bytes from protocol response", buffer_len);
            }
        }
        
        if (protocol_response) {
            free(protocol_response);
        }
    } else {
        // Fallback: raw socket reading
        log_message(LOG_DEBUG, "EXEC: Protocol receive failed, falling back to raw read");
        
        while ((n = recv(ss_socket, recv_buf, sizeof(recv_buf) - 1, 0)) > 0) {
            log_message(LOG_DEBUG, "EXEC: Raw read received %d bytes", n);
            total_received += n;
            
            if ((size_t)buffer_len + (size_t)n < sizeof(file_buffer)) {
                memcpy(file_buffer + buffer_len, recv_buf, n);
                buffer_len += n;
            } else {
                log_message(LOG_WARN, "EXEC: File too large, truncating");
                break;
            }
            
            // Small delay to prevent tight loop
            usleep(1000);
        }
        
        log_message(LOG_DEBUG, "EXEC: Raw read completed, total %d bytes", total_received);
    }
    
    close(ss_socket);
    
    if (buffer_len == 0) {
        log_message(LOG_WARN, "No file content received for EXEC");
        send_message(socket_fd, RESP_ERR_SERVER_ERROR, "Failed to read file");
        return;
    }
    
    file_buffer[buffer_len] = '\0'; // Ensure null termination
    log_message(LOG_INFO, "Downloaded %d bytes for EXEC: '%.*s'", buffer_len, 
                (buffer_len > 100) ? 100 : buffer_len, file_buffer);
    
    // === TEMP FILE CREATION ===
    char tmp_filename[] = "/tmp/docs_exec_XXXXXX";
    int fd = mkstemp(tmp_filename);
    if (fd < 0) {
        log_message(LOG_ERROR, "Failed to create temp file for EXEC");
        send_message(socket_fd, RESP_ERR_SERVER_ERROR, "Failed to create temp file");
        return;
    }
    
    log_message(LOG_DEBUG, "EXEC: Temp file created: %s", tmp_filename);
    
    if (write(fd, file_buffer, buffer_len) < buffer_len) {
        log_message(LOG_ERROR, "Failed to write to temp file");
        close(fd);
        unlink(tmp_filename);
        send_message(socket_fd, RESP_ERR_SERVER_ERROR, "Failed to write temp file");
        return;
    }
    
    close(fd);
    
    // Make executable
    if (chmod(tmp_filename, 0755) < 0) {
        log_message(LOG_WARN, "Failed to make temp file executable, but continuing...");
    }
    
    log_message(LOG_INFO, "Temp file created and prepared: %s", tmp_filename);
    
    // === SCRIPT EXECUTION WITH TIMEOUT ===
    // Use timeout command to limit execution time
    char command[512];
    snprintf(command, sizeof(command), "timeout -s KILL 10 sh %s 2>&1", tmp_filename);
    //                                  ^^^^^^^^^^^^^^^^^^^^^^
    //                                  10 second timeout, SIGKILL if exceeded
    
    log_message(LOG_DEBUG, "EXEC: Executing command with timeout: %s", command);
    
    FILE *p = popen(command, "r");
    if (!p) {
        log_message(LOG_ERROR, "Failed to execute script");
        unlink(tmp_filename);
        send_message(socket_fd, RESP_ERR_SERVER_ERROR, "Failed to execute");
        return;
    }
    
    log_message(LOG_DEBUG, "EXEC: Script execution started");
    
    // Read execution output with size limit
    char output_buffer[16384] = {0};
    int output_len = 0;
    char line_buf[1024];
    int line_count = 0;
    int max_lines = 500;  // Limit number of output lines
    
    while (fgets(line_buf, sizeof(line_buf), p) != NULL) {
        int line_len = strlen(line_buf);
        line_count++;
        
        if (line_count % 100 == 0) {
            log_message(LOG_DEBUG, "EXEC: Read %d lines so far", line_count);
        }
        
        if ((size_t)output_len + (size_t)line_len < sizeof(output_buffer) - 100) {
            strcat(output_buffer, line_buf);
            output_len += line_len;
        } else {
            log_message(LOG_WARN, "EXEC: Output buffer full at %d bytes, truncating", output_len);
            strcat(output_buffer, "\n[... Output truncated - buffer limit reached ...]\n");
            output_len = strlen(output_buffer);
            break;
        }
        
        // Safety: If too many lines, stop reading even if buffer not full
        if (line_count >= max_lines) {
            log_message(LOG_WARN, "EXEC: Too many output lines (%d), truncating", line_count);
            strcat(output_buffer, "\n[... Output truncated - line limit reached ...]\n");
            output_len = strlen(output_buffer);
            break;
        }
    }
    
    int exit_status = pclose(p);
    
    // Check if timeout occurred (exit code 124 from timeout command, or 137 = 128+SIGKILL)
    if (WIFEXITED(exit_status)) {
        int actual_exit = WEXITSTATUS(exit_status);
        if (actual_exit == 124 || actual_exit == 137) {
            log_message(LOG_WARN, "EXEC: Script execution TIMED OUT (exit code: %d)", actual_exit);
            if (output_len < sizeof(output_buffer) - 100) {
                strcat(output_buffer, "\n[ERROR: Script execution timed out after 10 seconds]\n");
                output_len = strlen(output_buffer);
            }
        } else {
            log_message(LOG_DEBUG, "EXEC: Script execution completed, exit status: %d", actual_exit);
        }
    } else if (WIFSIGNALED(exit_status)) {
        int sig = WTERMSIG(exit_status);
        log_message(LOG_WARN, "EXEC: Script terminated by signal %d", sig);
    }
    
    // Cleanup temp file
    if (unlink(tmp_filename) < 0) {
        log_message(LOG_WARN, "Failed to remove temp file: %s", tmp_filename);
    }
    
    log_message(LOG_INFO, "Script execution completed, output %d bytes", output_len);
    
    // Send output back to client
    log_message(LOG_DEBUG, "EXEC: Sending response to client");
    
    if (send_message(socket_fd, RESP_OK, output_buffer) < 0) {
        log_message(LOG_ERROR, "Failed to send EXEC response to client");
    } else {
        log_message(LOG_INFO, "EXEC: Response sent successfully");
    }
}

void handle_checkpoint(const char *payload, int payload_len, int socket_fd) {
    // Parse payload: filename|username|tag|
    char filename[MAX_FILENAME_LEN] = {0};
    char username[MAX_USERNAME_LEN] = {0};
    char tag[64] = {0};
    
    int offset = 0;
    extract_string_from_payload(payload, payload_len, filename, &offset);
    extract_string_from_payload(payload, payload_len, username, &offset);
    extract_string_from_payload(payload, payload_len, tag, &offset);
    
    log_message(LOG_INFO, "CHECKPOINT request: filename=%s, user=%s, tag=%s", filename, username, tag);
    
    // Look up file in index
    pthread_mutex_lock(&g_file_index_mutex);
    
    FileInfo *file_info = find_file_by_name_hashtable(filename);
    
    if (!file_info) {
        pthread_mutex_unlock(&g_file_index_mutex);
        log_message(LOG_WARN, "File not found: %s", filename);
        send_message(socket_fd, RESP_ERR_FILE_NOT_FOUND, "File not found");
        return;
    }
    
    // Check write permission
    int has_write_access = 0;
    if (strcmp(file_info->owner, username) == 0) {
        has_write_access = 1;
    } else {
        for (int i = 0; i < file_info->acl_count; i++) {
            if (strcmp(file_info->acl[i].username, username) == 0 && 
                file_info->acl[i].permission == PERM_WRITE) {
                has_write_access = 1;
                break;
            }
        }
    }
    
    if (!has_write_access) {
        pthread_mutex_unlock(&g_file_index_mutex);
        log_message(LOG_WARN, "CHECKPOINT denied: %s has no write access to %s", username, filename);
        send_message(socket_fd, RESP_ERR_ACCESS_DENIED, "Write access required");
        return;
    }
    
    // Get SS info
    if (file_info->replica_count == 0) {
        pthread_mutex_unlock(&g_file_index_mutex);
        log_message(LOG_ERROR, "File has no replicas: %s", filename);
        send_message(socket_fd, RESP_ERR_SERVER_ERROR, "No replicas available");
        return;
    }
    
    int ss_index = file_info->replica_indices[0];
    if (ss_index < 0 || ss_index >= g_storage_server_count) {
        pthread_mutex_unlock(&g_file_index_mutex);
        log_message(LOG_ERROR, "Invalid replica index: %d", ss_index);
        send_message(socket_fd, RESP_ERR_SERVER_ERROR, "Storage server unavailable");
        return;
    }
    
    StorageServer *ss = &g_storage_servers[ss_index];
    pthread_mutex_unlock(&g_file_index_mutex);
    
    // Connect to SS and create checkpoint
    int ss_socket = socket(AF_INET, SOCK_STREAM, 0);
    if (ss_socket < 0) {
        log_message(LOG_ERROR, "Failed to create socket for SS");
        send_message(socket_fd, RESP_ERR_SERVER_ERROR, "Internal error");
        return;
    }
    
    struct sockaddr_in ss_addr;
    ss_addr.sin_family = AF_INET;
    ss_addr.sin_port = htons(ss->client_port);
    inet_pton(AF_INET, ss->ip, &ss_addr.sin_addr);
    
    if (connect(ss_socket, (struct sockaddr *)&ss_addr, sizeof(ss_addr)) < 0) {
        log_message(LOG_ERROR, "Failed to connect to SS for checkpoint");
        close(ss_socket);
        send_message(socket_fd, RESP_ERR_SERVER_ERROR, "Storage Server unavailable");
        return;
    }
    
    // Send checkpoint request to SS
    char ss_payload[512];
    snprintf(ss_payload, sizeof(ss_payload), "%s|%s|%s|", filename, tag, username);
    
    if (send_message(ss_socket, REQ_SS_CREATE_CHECKPOINT, ss_payload) < 0) {
        log_message(LOG_ERROR, "Failed to send checkpoint to SS");
        close(ss_socket);
        send_message(socket_fd, RESP_ERR_SERVER_ERROR, "Storage Server error");
        return;
    }
    
    MessageHeader ss_header;
    char *ss_response = NULL;
    if (recv_message(ss_socket, &ss_header, &ss_response) < 0) {
        log_message(LOG_ERROR, "Failed to receive checkpoint response from SS");
        close(ss_socket);
        send_message(socket_fd, RESP_ERR_SERVER_ERROR, "Storage Server error");
        return;
    }
    
    close(ss_socket);
    
    if (ss_header.command_code != RESP_OK) {
        log_message(LOG_ERROR, "SS failed to create checkpoint: %s", ss_response ? ss_response : "");
        send_message(socket_fd, RESP_ERR_SERVER_ERROR, "Failed to create checkpoint");
        if (ss_response) free(ss_response);
        return;
    }
    
    if (ss_response) free(ss_response);
    
    log_message(LOG_INFO, "Checkpoint created: %s tag %s", filename, tag);
    send_message(socket_fd, RESP_OK, "Checkpoint created successfully");
}

void handle_view_checkpoint(const char *payload, int payload_len, int socket_fd) {
    // Parse payload: filename|username|tag|
    char filename[MAX_FILENAME_LEN] = {0};
    char username[MAX_USERNAME_LEN] = {0};
    char tag[64] = {0};
    
    int offset = 0;
    extract_string_from_payload(payload, payload_len, filename, &offset);
    extract_string_from_payload(payload, payload_len, username, &offset);
    extract_string_from_payload(payload, payload_len, tag, &offset);
    
    log_message(LOG_INFO, "VIEW_CHECKPOINT request: filename=%s, user=%s, tag=%s", filename, username, tag);
    
    // Look up file in index
    pthread_mutex_lock(&g_file_index_mutex);
    
    FileInfo *file_info = find_file_by_name_hashtable(filename);
    
    if (!file_info) {
        pthread_mutex_unlock(&g_file_index_mutex);
        log_message(LOG_WARN, "File not found: %s", filename);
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
                has_read_access = 1;  // READ or WRITE permission allows viewing checkpoints
                break;
            }
        }
    }
    
    if (!has_read_access) {
        pthread_mutex_unlock(&g_file_index_mutex);
        log_message(LOG_WARN, "VIEW_CHECKPOINT denied: %s has no access to %s", username, filename);
        send_message(socket_fd, RESP_ERR_ACCESS_DENIED, "Access denied");
        return;
    }
    
    // Get SS info
    if (file_info->replica_count == 0) {
        pthread_mutex_unlock(&g_file_index_mutex);
        log_message(LOG_ERROR, "File has no replicas: %s", filename);
        send_message(socket_fd, RESP_ERR_SERVER_ERROR, "No replicas available");
        return;
    }
    
    int ss_index = file_info->replica_indices[0];
    if (ss_index < 0 || ss_index >= g_storage_server_count) {
        pthread_mutex_unlock(&g_file_index_mutex);
        log_message(LOG_ERROR, "Invalid replica index: %d", ss_index);
        send_message(socket_fd, RESP_ERR_SERVER_ERROR, "Storage server unavailable");
        return;
    }
    
    StorageServer *ss = &g_storage_servers[ss_index];
    pthread_mutex_unlock(&g_file_index_mutex);
    
    // Return SS info to client for direct connection
    char response_payload[256];
    snprintf(response_payload, sizeof(response_payload), "%s|%d|", ss->ip, ss->client_port);
    
    log_message(LOG_INFO, "VIEW_CHECKPOINT: returning SS %s:%d to client", ss->ip, ss->client_port);
    send_message(socket_fd, RESP_OK, response_payload);
}

void handle_revert_checkpoint(const char *payload, int payload_len, int socket_fd) {
    // Parse payload: filename|username|tag|
    char filename[MAX_FILENAME_LEN] = {0};
    char username[MAX_USERNAME_LEN] = {0};
    char tag[64] = {0};
    
    int offset = 0;
    extract_string_from_payload(payload, payload_len, filename, &offset);
    extract_string_from_payload(payload, payload_len, username, &offset);
    extract_string_from_payload(payload, payload_len, tag, &offset);
    
    log_message(LOG_INFO, "REVERT request: filename=%s, user=%s, tag=%s", filename, username, tag);
    
    // Look up file in index
    pthread_mutex_lock(&g_file_index_mutex);
    
    FileInfo *file_info = find_file_by_name_hashtable(filename);
    
    if (!file_info) {
        pthread_mutex_unlock(&g_file_index_mutex);
        log_message(LOG_WARN, "File not found: %s", filename);
        send_message(socket_fd, RESP_ERR_FILE_NOT_FOUND, "File not found");
        return;
    }
    
    // Check write permission
    int has_write_access = 0;
    if (strcmp(file_info->owner, username) == 0) {
        has_write_access = 1;
    } else {
        for (int i = 0; i < file_info->acl_count; i++) {
            if (strcmp(file_info->acl[i].username, username) == 0 && 
                file_info->acl[i].permission == PERM_WRITE) {
                has_write_access = 1;
                break;
            }
        }
    }
    
    if (!has_write_access) {
        pthread_mutex_unlock(&g_file_index_mutex);
        log_message(LOG_WARN, "REVERT denied: %s has no write access to %s", username, filename);
        send_message(socket_fd, RESP_ERR_ACCESS_DENIED, "Write access required");
        return;
    }
    
    // Get SS info
    if (file_info->replica_count == 0) {
        pthread_mutex_unlock(&g_file_index_mutex);
        log_message(LOG_ERROR, "File has no replicas: %s", filename);
        send_message(socket_fd, RESP_ERR_SERVER_ERROR, "No replicas available");
        return;
    }
    
    int ss_index = file_info->replica_indices[0];
    if (ss_index < 0 || ss_index >= g_storage_server_count) {
        pthread_mutex_unlock(&g_file_index_mutex);
        log_message(LOG_ERROR, "Invalid replica index: %d", ss_index);
        send_message(socket_fd, RESP_ERR_SERVER_ERROR, "Storage server unavailable");
        return;
    }
    
    StorageServer *ss = &g_storage_servers[ss_index];
    pthread_mutex_unlock(&g_file_index_mutex);
    
    // Connect to SS and revert checkpoint
    int ss_socket = socket(AF_INET, SOCK_STREAM, 0);
    if (ss_socket < 0) {
        log_message(LOG_ERROR, "Failed to create socket for SS");
        send_message(socket_fd, RESP_ERR_SERVER_ERROR, "Internal error");
        return;
    }
    
    struct sockaddr_in ss_addr;
    ss_addr.sin_family = AF_INET;
    ss_addr.sin_port = htons(ss->client_port);
    inet_pton(AF_INET, ss->ip, &ss_addr.sin_addr);
    
    if (connect(ss_socket, (struct sockaddr *)&ss_addr, sizeof(ss_addr)) < 0) {
        log_message(LOG_ERROR, "Failed to connect to SS for revert");
        close(ss_socket);
        send_message(socket_fd, RESP_ERR_SERVER_ERROR, "Storage Server unavailable");
        return;
    }
    
    // Send revert request to SS
    char ss_payload[512];
    snprintf(ss_payload, sizeof(ss_payload), "%s|%s|", filename, tag);
    
    if (send_message(ss_socket, REQ_SS_REVERT_CHECKPOINT, ss_payload) < 0) {
        log_message(LOG_ERROR, "Failed to send revert to SS");
        close(ss_socket);
        send_message(socket_fd, RESP_ERR_SERVER_ERROR, "Storage Server error");
        return;
    }
    
    MessageHeader ss_header;
    char *ss_response = NULL;
    if (recv_message(ss_socket, &ss_header, &ss_response) < 0) {
        log_message(LOG_ERROR, "Failed to receive revert response from SS");
        close(ss_socket);
        send_message(socket_fd, RESP_ERR_SERVER_ERROR, "Storage Server error");
        return;
    }
    
    close(ss_socket);
    
    if (ss_header.command_code != RESP_OK) {
        log_message(LOG_ERROR, "SS failed to revert checkpoint: %s", ss_response ? ss_response : "");
        send_message(socket_fd, RESP_ERR_SERVER_ERROR, "Failed to revert checkpoint");
        if (ss_response) free(ss_response);
        return;
    }
    
    if (ss_response) free(ss_response);
    
    log_message(LOG_INFO, "File reverted: %s to tag %s", filename, tag);
    send_message(socket_fd, RESP_OK, "File reverted successfully");
}

void handle_list_checkpoints(const char *payload, int payload_len, int socket_fd) {
    // Parse payload: filename|username|
    char filename[MAX_FILENAME_LEN] = {0};
    char username[MAX_USERNAME_LEN] = {0};
    
    int offset = 0;
    extract_string_from_payload(payload, payload_len, filename, &offset);
    extract_string_from_payload(payload, payload_len, username, &offset);
    
    log_message(LOG_INFO, "LIST_CHECKPOINTS request: filename=%s, user=%s", filename, username);
    
    // Look up file in index
    pthread_mutex_lock(&g_file_index_mutex);
    
    FileInfo *file_info = find_file_by_name_hashtable(filename);
    
    if (!file_info) {
        pthread_mutex_unlock(&g_file_index_mutex);
        log_message(LOG_WARN, "File not found: %s", filename);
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
        log_message(LOG_WARN, "LIST_CHECKPOINTS denied: %s has no access to %s", username, filename);
        send_message(socket_fd, RESP_ERR_ACCESS_DENIED, "Access denied");
        return;
    }
    
    // Get SS info
    if (file_info->replica_count == 0) {
        pthread_mutex_unlock(&g_file_index_mutex);
        log_message(LOG_ERROR, "File has no replicas: %s", filename);
        send_message(socket_fd, RESP_ERR_SERVER_ERROR, "No replicas available");
        return;
    }
    
    int ss_index = file_info->replica_indices[0];
    if (ss_index < 0 || ss_index >= g_storage_server_count) {
        pthread_mutex_unlock(&g_file_index_mutex);
        log_message(LOG_ERROR, "Invalid replica index: %d", ss_index);
        send_message(socket_fd, RESP_ERR_SERVER_ERROR, "Storage server unavailable");
        return;
    }
    
    StorageServer *ss = &g_storage_servers[ss_index];
    pthread_mutex_unlock(&g_file_index_mutex);
    
    // Return SS info to client for direct connection
    char response_payload[256];
    snprintf(response_payload, sizeof(response_payload), "%s|%d|", ss->ip, ss->client_port);
    
    log_message(LOG_INFO, "LIST_CHECKPOINTS: returning SS %s:%d to client", ss->ip, ss->client_port);
    send_message(socket_fd, RESP_OK, response_payload);
}

/* ============================================================================
   USER PERSISTENCE FUNCTIONS
   ============================================================================ */

int load_users_from_disk() {
    log_message(LOG_DEBUG, "=== LOAD USERS START ===");
    
    FILE *f = fopen(USER_DB_FILE, "r");
    if (!f) {
        log_message(LOG_INFO, "No user database file found, starting fresh");
        return 0;  // Not an error, just no previous users
    }
    
    pthread_mutex_lock(&g_all_users_mutex);
    
    char line[MAX_USERNAME_LEN + 2];  // +2 for newline and null terminator
    while (fgets(line, sizeof(line), f)) {
        // Trim newline
        line[strcspn(line, "\n")] = '\0';
        line[strcspn(line, "\r")] = '\0';
        
        if (strlen(line) > 0) {
            // Allocate memory for new user
            g_all_users = (char **)realloc(g_all_users, (g_all_users_count + 1) * sizeof(char *));
            if (!g_all_users) {
                log_message(LOG_ERROR, "Failed to allocate memory for user list");
                fclose(f);
                pthread_mutex_unlock(&g_all_users_mutex);
                return -1;
            }
            
            g_all_users[g_all_users_count] = (char *)malloc(MAX_USERNAME_LEN);
            if (!g_all_users[g_all_users_count]) {
                log_message(LOG_ERROR, "Failed to allocate memory for username");
                fclose(f);
                pthread_mutex_unlock(&g_all_users_mutex);
                return -1;
            }
            
            strncpy(g_all_users[g_all_users_count], line, MAX_USERNAME_LEN - 1);
            g_all_users[g_all_users_count][MAX_USERNAME_LEN - 1] = '\0';
            g_all_users_count++;
            
            log_message(LOG_DEBUG, "Loaded user: %s", line);
        }
    }
    
    fclose(f);
    pthread_mutex_unlock(&g_all_users_mutex);
    
    log_message(LOG_INFO, "Loaded %d registered users from disk", g_all_users_count);
    log_message(LOG_DEBUG, "=== LOAD USERS END ===");
    return 0;
}

int save_user_to_disk(const char *username) {
    log_message(LOG_DEBUG, "Saving new user to disk: %s", username);
    
    FILE *f = fopen(USER_DB_FILE, "a");
    if (!f) {
        log_message(LOG_ERROR, "Failed to open user database for writing: %s", USER_DB_FILE);
        return -1;
    }
    
    fprintf(f, "%s\n", username);
    fclose(f);
    
    log_message(LOG_DEBUG, "User saved to disk: %s", username);
    return 0;
}

/* ============================================================================
   METADATA PERSISTENCE FUNCTIONS
   ============================================================================ */

int save_metadata_to_disk() {
    log_message(LOG_DEBUG, "=== SAVE METADATA START ===");
    
    pthread_mutex_lock(&g_file_index_mutex);
    
    FILE *f = fopen(METADATA_PERSIST_FILE, "wb");
    if (!f) {
        log_message(LOG_ERROR, "Failed to open metadata file for writing: %s", METADATA_PERSIST_FILE);
        pthread_mutex_unlock(&g_file_index_mutex);
        return -1;
    }
    
    // Write file count
    if (fwrite(&g_file_index_count, sizeof(int), 1, f) != 1) {
        log_message(LOG_ERROR, "Failed to write file count");
        fclose(f);
        pthread_mutex_unlock(&g_file_index_mutex);
        return -1;
    }
    log_message(LOG_DEBUG, "Writing %d files to metadata", g_file_index_count);
    
    // Write each FileInfo
    for (int i = 0; i < g_file_index_count; i++) {
        FileInfo *fi = g_file_index[i];
        
        // Write basic file info
        if (fwrite(fi->filename, sizeof(char), MAX_FILENAME_LEN, f) != MAX_FILENAME_LEN ||
            fwrite(fi->owner, sizeof(char), MAX_USERNAME_LEN, f) != MAX_USERNAME_LEN ||
            fwrite(&fi->created_at, sizeof(time_t), 1, f) != 1 ||
            fwrite(&fi->last_modified, sizeof(time_t), 1, f) != 1 ||
            fwrite(&fi->last_accessed, sizeof(time_t), 1, f) != 1 ||
            fwrite(fi->last_accessed_by, sizeof(char), MAX_USERNAME_LEN, f) != MAX_USERNAME_LEN ||
            fwrite(&fi->file_size_bytes, sizeof(int), 1, f) != 1 ||
            fwrite(&fi->word_count, sizeof(int), 1, f) != 1 ||
            fwrite(&fi->char_count, sizeof(int), 1, f) != 1) {
            log_message(LOG_ERROR, "Failed to write file info for: %s", fi->filename);
            fclose(f);
            pthread_mutex_unlock(&g_file_index_mutex);
            return -1;
        }
        
        // Write ACL count and entries
        if (fwrite(&fi->acl_count, sizeof(int), 1, f) != 1) {
            log_message(LOG_ERROR, "Failed to write ACL count for: %s", fi->filename);
            fclose(f);
            pthread_mutex_unlock(&g_file_index_mutex);
            return -1;
        }
        
        for (int j = 0; j < fi->acl_count; j++) {
            if (fwrite(fi->acl[j].username, sizeof(char), MAX_USERNAME_LEN, f) != MAX_USERNAME_LEN ||
                fwrite(&fi->acl[j].permission, sizeof(int), 1, f) != 1) {
                log_message(LOG_ERROR, "Failed to write ACL entry for: %s", fi->filename);
                fclose(f);
                pthread_mutex_unlock(&g_file_index_mutex);
                return -1;
            }
        }
        
        // Write replica count and SS info (IP + ports only, pointers will be reconstructed)
        if (fwrite(&fi->replica_count, sizeof(int), 1, f) != 1) {
            log_message(LOG_ERROR, "Failed to write replica count for: %s", fi->filename);
            fclose(f);
            pthread_mutex_unlock(&g_file_index_mutex);
            return -1;
        }
        
        for (int j = 0; j < fi->replica_count; j++) {
            int ss_index = fi->replica_indices[j];
            if (ss_index < 0 || ss_index >= g_storage_server_count) {
                log_message(LOG_ERROR, "Invalid SS index %d for file: %s", ss_index, fi->filename);
                fclose(f);
                pthread_mutex_unlock(&g_file_index_mutex);
                return -1;
            }
            
            StorageServer *ss = &g_storage_servers[ss_index];
            if (fwrite(ss->ip, sizeof(char), MAX_IP_LEN, f) != MAX_IP_LEN ||
                fwrite(&ss->nm_port, sizeof(int), 1, f) != 1 ||
                fwrite(&ss->client_port, sizeof(int), 1, f) != 1) {
                log_message(LOG_ERROR, "Failed to write replica info for: %s", fi->filename);
                fclose(f);
                pthread_mutex_unlock(&g_file_index_mutex);
                return -1;
            }
        }
        
        log_message(LOG_DEBUG, "Saved metadata for file: %s (owner=%s, acl=%d, replicas=%d)",
                   fi->filename, fi->owner, fi->acl_count, fi->replica_count);
    }
    
    fclose(f);
    pthread_mutex_unlock(&g_file_index_mutex);
    
    log_message(LOG_INFO, "Metadata saved successfully: %d files", g_file_index_count);
    log_message(LOG_DEBUG, "=== SAVE METADATA END ===");
    return 0;
}

int load_metadata_from_disk() {
    log_message(LOG_DEBUG, "=== LOAD METADATA START ===");
    
    FILE *f = fopen(METADATA_PERSIST_FILE, "rb");
    if (!f) {
        log_message(LOG_INFO, "No metadata file found, starting fresh");
        return 0;  // Not an error, just no previous metadata
    }
    
    pthread_mutex_lock(&g_file_index_mutex);
    pthread_mutex_lock(&g_storage_servers_mutex);
    
    // Read file count
    int file_count = 0;
    if (fread(&file_count, sizeof(int), 1, f) != 1) {
        log_message(LOG_ERROR, "Failed to read file count from metadata");
        fclose(f);
        pthread_mutex_unlock(&g_storage_servers_mutex);
        pthread_mutex_unlock(&g_file_index_mutex);
        return -1;
    }
    log_message(LOG_DEBUG, "Loading %d files from metadata", file_count);
    
    // Read each FileInfo
    for (int i = 0; i < file_count; i++) {
        FileInfo *fi = (FileInfo *)malloc(sizeof(FileInfo));
        if (!fi) {
            log_message(LOG_ERROR, "Memory allocation failed for FileInfo");
            fclose(f);
            pthread_mutex_unlock(&g_storage_servers_mutex);
            pthread_mutex_unlock(&g_file_index_mutex);
            return -1;
        }
        memset(fi, 0, sizeof(FileInfo));
        
        // Read basic file info
        if (fread(fi->filename, sizeof(char), MAX_FILENAME_LEN, f) != MAX_FILENAME_LEN ||
            fread(fi->owner, sizeof(char), MAX_USERNAME_LEN, f) != MAX_USERNAME_LEN ||
            fread(&fi->created_at, sizeof(time_t), 1, f) != 1 ||
            fread(&fi->last_modified, sizeof(time_t), 1, f) != 1 ||
            fread(&fi->last_accessed, sizeof(time_t), 1, f) != 1 ||
            fread(fi->last_accessed_by, sizeof(char), MAX_USERNAME_LEN, f) != MAX_USERNAME_LEN ||
            fread(&fi->file_size_bytes, sizeof(int), 1, f) != 1 ||
            fread(&fi->word_count, sizeof(int), 1, f) != 1 ||
            fread(&fi->char_count, sizeof(int), 1, f) != 1) {
            log_message(LOG_ERROR, "Failed to read file info at index %d", i);
            free(fi);
            fclose(f);
            pthread_mutex_unlock(&g_storage_servers_mutex);
            pthread_mutex_unlock(&g_file_index_mutex);
            return -1;
        }
        
        // Read ACL count and entries
        if (fread(&fi->acl_count, sizeof(int), 1, f) != 1) {
            log_message(LOG_ERROR, "Failed to read ACL count for: %s", fi->filename);
            free(fi);
            fclose(f);
            pthread_mutex_unlock(&g_storage_servers_mutex);
            pthread_mutex_unlock(&g_file_index_mutex);
            return -1;
        }
        
        if (fi->acl_count > 0) {
            fi->acl = (FilePermission *)malloc(fi->acl_count * sizeof(FilePermission));
            if (!fi->acl) {
                log_message(LOG_ERROR, "Memory allocation failed for ACL");
                free(fi);
                fclose(f);
                pthread_mutex_unlock(&g_storage_servers_mutex);
                pthread_mutex_unlock(&g_file_index_mutex);
                return -1;
            }
            
            for (int j = 0; j < fi->acl_count; j++) {
                if (fread(fi->acl[j].username, sizeof(char), MAX_USERNAME_LEN, f) != MAX_USERNAME_LEN ||
                    fread(&fi->acl[j].permission, sizeof(int), 1, f) != 1) {
                    log_message(LOG_ERROR, "Failed to read ACL entry for: %s", fi->filename);
                    free(fi->acl);
                    free(fi);
                    fclose(f);
                    pthread_mutex_unlock(&g_storage_servers_mutex);
                    pthread_mutex_unlock(&g_file_index_mutex);
                    return -1;
                }
            }
        } else {
            fi->acl = NULL;
        }
        
        // Read replica count and SS info
        if (fread(&fi->replica_count, sizeof(int), 1, f) != 1) {
            log_message(LOG_ERROR, "Failed to read replica count for: %s", fi->filename);
            if (fi->acl) free(fi->acl);
            free(fi);
            fclose(f);
            pthread_mutex_unlock(&g_storage_servers_mutex);
            pthread_mutex_unlock(&g_file_index_mutex);
            return -1;
        }
        
        if (fi->replica_count > 0) {
            fi->replica_indices = (int *)malloc(fi->replica_count * sizeof(int));
            if (!fi->replica_indices) {
                log_message(LOG_ERROR, "Memory allocation failed for replicas");
                if (fi->acl) free(fi->acl);
                free(fi);
                fclose(f);
                pthread_mutex_unlock(&g_storage_servers_mutex);
                pthread_mutex_unlock(&g_file_index_mutex);
                return -1;
            }
            
            for (int j = 0; j < fi->replica_count; j++) {
                char ss_ip[MAX_IP_LEN];
                int ss_nm_port;
                int ss_client_port;
                
                if (fread(ss_ip, sizeof(char), MAX_IP_LEN, f) != MAX_IP_LEN ||
                    fread(&ss_nm_port, sizeof(int), 1, f) != 1 ||
                    fread(&ss_client_port, sizeof(int), 1, f) != 1) {
                    log_message(LOG_ERROR, "Failed to read replica info for: %s", fi->filename);
                    free(fi->replica_indices);
                    if (fi->acl) free(fi->acl);
                    free(fi);
                    fclose(f);
                    pthread_mutex_unlock(&g_storage_servers_mutex);
                    pthread_mutex_unlock(&g_file_index_mutex);
                    return -1;
                }
                
                // Find or create matching SS in g_storage_servers
                int ss_index = -1;
                for (int k = 0; k < g_storage_server_count; k++) {
                    if (strcmp(g_storage_servers[k].ip, ss_ip) == 0 &&
                        g_storage_servers[k].client_port == ss_client_port) {
                        ss_index = k;
                        break;
                    }
                }
                
                // If SS not found, create a placeholder (will be updated when SS registers)
                if (ss_index == -1) {
                    // Skip invalid SS entries (e.g., with no IP)
                    if (strlen(ss_ip) == 0 || ss_client_port <= 0) {
                        log_message(LOG_WARN, "Skipping invalid SS entry: IP='%s' PORT=%d", ss_ip, ss_client_port);
                        fi->replica_indices[j] = -1;  // Mark as invalid
                    } else {
                        g_storage_servers = (StorageServer *)realloc(g_storage_servers,
                                                                      (g_storage_server_count + 1) * sizeof(StorageServer));
                        ss_index = g_storage_server_count;
                        StorageServer *new_ss = &g_storage_servers[ss_index];
                        memset(new_ss, 0, sizeof(StorageServer));
                        strncpy(new_ss->ip, ss_ip, MAX_IP_LEN - 1);
                        new_ss->nm_port = ss_nm_port;
                        new_ss->client_port = ss_client_port;
                        new_ss->is_alive = 0;  // Mark as not alive until it registers
                        g_storage_server_count++;
                        
                        log_message(LOG_DEBUG, "Created placeholder SS: %s:%d (not yet registered)",
                                   ss_ip, ss_client_port);
                        fi->replica_indices[j] = ss_index;
                    }
                } else {
                    fi->replica_indices[j] = ss_index;
                }
            }
        } else {
            fi->replica_indices = NULL;
        }
        
        // Add to file index
        g_file_index = (FileInfo **)realloc(g_file_index,
                                            (g_file_index_count + 1) * sizeof(FileInfo *));
        g_file_index[g_file_index_count] = fi;
        add_file_to_hash_table(fi);  // Add to hashtable for O(1) lookup
        g_file_index_count++;
        
        log_message(LOG_DEBUG, "Loaded metadata for file: %s (owner=%s, acl=%d, replicas=%d)",
                   fi->filename, fi->owner, fi->acl_count, fi->replica_count);
    }
    
    fclose(f);
    pthread_mutex_unlock(&g_storage_servers_mutex);
    pthread_mutex_unlock(&g_file_index_mutex);
    
    log_message(LOG_INFO, "Metadata loaded successfully: %d files", file_count);
    log_message(LOG_DEBUG, "=== LOAD METADATA END ===");
    return 0;
}


//--------------------------LLM CODE ENDS------------------------------------------------------------