//--------------------------LLM CODE BEGINS-----------------------------------------------

#ifndef STORAGESERVER_H
#define STORAGESERVER_H

#include <pthread.h>
#include "protocol.h"

/* ============================================================================
   DATA STRUCTURES
   ============================================================================ */

   
typedef struct {
    char filename[MAX_FILENAME_LEN];
    int sentence_index;
    char locked_by_user[MAX_USERNAME_LEN];
    time_t lock_acquired_time;
    char session_token[256];
    int socket_fd;  // Track which connection owns this lock
} SentenceLock;

typedef struct {
    int sentence_index;
    char *original_content;      // Before modifications
    char *current_content;       // After updates
    int word_count;
} WriteBuffer;

/* ============================================================================
   STORAGE SERVER CONFIG
   ============================================================================ */

typedef struct {
    char ip[MAX_IP_LEN];
    int nm_port;
    int client_port;
    char storage_directory[256];
    char nm_ip[MAX_IP_LEN];
} SSConfig;

extern SSConfig g_ss_config;

/* ============================================================================
   GLOBAL DATA STRUCTURES (protected by mutexes)
   ============================================================================ */

extern pthread_mutex_t g_sentence_locks_mutex;
extern pthread_mutex_t g_file_io_mutex;

extern SentenceLock *g_active_locks;
extern int g_active_locks_count;

/* ============================================================================
   STORAGE SERVER FUNCTIONS
   ============================================================================ */

// Main thread handler for incoming client connections
void *handle_ss_connection(void *arg);

// Handle specific request types
void handle_ss_register(const char *nm_ip, int nm_port, const char *ss_ip, 
                        int client_port, const char *file_list);
void handle_ss_create(const char *payload, int payload_len, int socket_fd);
void handle_ss_delete(const char *payload, int payload_len, int socket_fd);
void handle_ss_read(const char *payload, int payload_len, int socket_fd);
void handle_ss_write_lock(const char *payload, int payload_len, int socket_fd);
void handle_ss_update_word(const char *payload, int payload_len, int socket_fd);
void handle_ss_etirw(const char *payload, int payload_len, int socket_fd);
void handle_ss_stream(const char *payload, int payload_len, int socket_fd);
void handle_ss_undo(const char *payload, int payload_len, int socket_fd);
void handle_ss_info(const char *payload, int payload_len, int socket_fd);
// Add these with your other handler declarations
void handle_ss_create_checkpoint(const char *payload, int payload_len, int socket_fd);
void handle_ss_view_checkpoint(const char *payload, int payload_len, int socket_fd);
void handle_ss_revert_checkpoint(const char *payload, int payload_len, int socket_fd);
void handle_ss_list_checkpoints(const char *payload, int payload_len, int socket_fd);

// Helper functions for file I/O
char **load_file_and_parse_sentences(const char *filename, int *sentence_count);
int save_sentences_to_file(const char *filename, char **sentences, int sentence_count);
int count_words_in_sentence(const char *sentence);
char *update_word_in_sentence(const char *sentence, int word_index, const char *new_content);
char **split_sentence_on_delimiters(const char *sentence, int *new_sentence_count);

// Helper functions for locking
int acquire_sentence_lock(const char *filename, int sentence_index, 
                          const char *username, char *session_token, int socket_fd);
int release_sentence_lock(const char *filename, int sentence_index, 
                          const char *session_token);
int is_sentence_locked(const char *filename, int sentence_index);
const char *get_lock_owner(const char *filename, int sentence_index);

// Helper functions for file management
int create_backup(const char *filename);
int file_exists(const char *filename);
char *read_file_from_disk(const char *filename);
int write_file_to_disk(const char *filename, const char *content);

// Utility functions
void free_sentences(char **sentences, int count);
void free_sentences(char **sentences, int sentence_count);

#endif // STORAGESERVER_H


//-------------------------------LLM CODE ENDS------------------------------------------