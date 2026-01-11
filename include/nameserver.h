//--------------------------LLM CODE BEGINS-----------------------------------------------

#ifndef NAMESERVER_H
#define NAMESERVER_H

#include <pthread.h>
#include "protocol.h"

/* ============================================================================
   DATA STRUCTURES
   ============================================================================ */

typedef struct {
    char ip[MAX_IP_LEN];
    int nm_port;
    int client_port;
    pthread_t health_check_thread;
    int is_alive;
    time_t last_heartbeat;
    int socket_fd;  // Connection to this SS
} StorageServer;

typedef struct {
    char username[MAX_USERNAME_LEN];
    char ip[MAX_IP_LEN];
    int port;
    time_t connected_time;
    int socket_fd;  // Connection to this client (if still connected)
} Client;

typedef struct {
    char username[MAX_USERNAME_LEN];
    int permission;  // PERM_READ (0) or PERM_WRITE (1)
} FilePermission;

typedef struct {
    char filename[MAX_FILENAME_LEN];
    char owner[MAX_USERNAME_LEN];
    time_t created_at;
    time_t last_modified;
    time_t last_accessed;
    char last_accessed_by[MAX_USERNAME_LEN];
    int file_size_bytes;
    int word_count;
    int char_count;
    
    // ACL
    FilePermission *acl;
    int acl_count;
    
    // Replica indices (instead of pointers to avoid invalidation on realloc)
    int *replica_indices;
    int replica_count;
} FileInfo;

/* ============================================================================
   LRU CACHE DATA STRUCTURES
   ============================================================================ */
//least frequently used
typedef struct CacheNode {
    struct CacheNode *prev;
    struct CacheNode *next;
    char filename[MAX_FILENAME_LEN];
    FileInfo *file_info;
    time_t access_time;
} CacheNode;  //represents a single node in the LRU doubly-linked list

typedef struct {
    CacheNode *head;  // Most recently used
    CacheNode *tail;  // Least recently used
    int size;
    int max_size;
} LRUCache;

/* ============================================================================
   HASHTABLE DATA STRUCTURES (for O(1) file lookup)
   ============================================================================ */

#define FILE_HASH_TABLE_SIZE 1024

typedef struct FileHashNode {
    FileInfo *info;
    struct FileHashNode *next;  // For collision chaining
} FileHashNode;

/* ============================================================================
   GLOBAL DATA STRUCTURES (protected by mutexes)
   ============================================================================ */

extern pthread_mutex_t g_storage_servers_mutex;
extern pthread_mutex_t g_connected_clients_mutex;
extern pthread_mutex_t g_file_index_mutex;
extern pthread_mutex_t g_file_cache_mutex;

extern StorageServer *g_storage_servers;
extern int g_storage_server_count;

extern Client *g_connected_clients;
extern int g_connected_client_count;

extern FileInfo **g_file_index;
extern int g_file_index_count;

extern LRUCache g_file_cache;

extern FileHashNode *g_file_hash_table[FILE_HASH_TABLE_SIZE];

/* ============================================================================
   NAME SERVER FUNCTIONS
   ============================================================================ */

// Main thread handler for incoming connections
void *handle_nm_connection(void *arg);

// Handle specific request types
void handle_register_ss(const char *payload, int payload_len, int socket_fd);
void handle_register_client(const char *payload, int payload_len, int socket_fd);
void handle_view_files(const char *payload, int payload_len, int socket_fd);
void handle_read_file(const char *payload, int payload_len, int socket_fd);
void handle_create_file(const char *payload, int payload_len, int socket_fd);
void handle_delete_file(const char *payload, int payload_len, int socket_fd);
void handle_write_lock(const char *payload, int payload_len, int socket_fd);
void handle_undo(const char *payload, int payload_len, int socket_fd);
void handle_info(const char *payload, int payload_len, int socket_fd);
void handle_stream(const char *payload, int payload_len, int socket_fd);
void handle_list_users(const char *payload, int payload_len, int socket_fd);
void handle_addaccess(const char *payload, int payload_len, int socket_fd);
void handle_remaccess(const char *payload, int payload_len, int socket_fd);
void handle_exec(const char *payload, int payload_len, int socket_fd);
// Add these declarations with your other handler declarations
void handle_checkpoint(const char *payload, int payload_len, int socket_fd);
void handle_view_checkpoint(const char *payload, int payload_len, int socket_fd);
void handle_revert_checkpoint(const char *payload, int payload_len, int socket_fd);
void handle_list_checkpoints(const char *payload, int payload_len, int socket_fd);

// Helper functions
FileInfo *find_file_by_name(const char *filename);
StorageServer *find_storage_server_for_file(const char *filename);
int user_has_read_access(const char *username, const char *filename);
int user_has_write_access(const char *username, const char *filename);
void add_storage_server(StorageServer *ss);
void add_client(Client *client);
void add_file_to_index(FileInfo *file_info);
void remove_file_from_index(const char *filename);

// Hashtable helper functions (for O(1) file lookup)
unsigned long hash_filename(const char *filename);
void add_file_to_hash_table(FileInfo *file_info);
FileInfo *find_file_by_name_hashtable(const char *filename);
void remove_file_from_hash_table(const char *filename);

// LRU Cache functions
void lru_cache_init(int max_size);
void lru_cache_put(const char *filename, FileInfo *file_info);
FileInfo *lru_cache_get(const char *filename);
void lru_cache_cleanup();


// Metadata persistence functions
int save_metadata_to_disk();
int load_metadata_from_disk();

#endif // NAMESERVER_H

//--------------------------LLM CODE ENDS-----------------------------------------------