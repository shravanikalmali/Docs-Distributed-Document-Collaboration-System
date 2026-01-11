//-----------------------LLM CODE BEGINS----------------------------------------------
#ifndef UTILS_H
#define UTILS_H

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <arpa/inet.h>
#include <unistd.h>
#include <pthread.h>   //for multithreading and mutex
#include "protocol.h"  //for messageHeader and command definitions

/* ============================================================================
   LOGGING UTILITIES
   ============================================================================ */

typedef enum {
    LOG_DEBUG,
    LOG_INFO,
    LOG_WARN, 
    LOG_ERROR
} LogLevel;

extern FILE *g_log_file;  //pointer to the log file used by all logging functions
extern pthread_mutex_t g_log_mutex;

void init_logging(const char *log_filename);
void close_logging();
void log_message(LogLevel level, const char *format, ...);
void log_request(const char *component, const char *source_ip, int source_port, 
                 const char *username, int command_code, const char *payload);
void log_response(const char *component, const char *dest_ip, int dest_port, 
                  int response_code, const char *details);

/* ============================================================================
   NETWORK UTILITIES
   ============================================================================ */

// Send a message with fixed header + payload
int send_message(int socket_fd, int command_code, const char *payload);

// Receive a message header (8 bytes)
int recv_message_header(int socket_fd, MessageHeader *header);

// Receive message payload
int recv_message_payload(int socket_fd, char *payload, int payload_length);

// Complete message receive
int recv_message(int socket_fd, MessageHeader *header, char **payload);

// Send message with retry logic (for packet loss handling)
int send_message_with_retry(int socket_fd, int command_code, const char *payload, int max_retries);

// Receive message with timeout (for packet loss handling)
int recv_message_with_timeout(int socket_fd, MessageHeader *header, char **payload, int timeout_seconds);

// Get current timestamp as string
void get_timestamp_string(char *buffer, int buffer_len);

// Generate a unique session token
void generate_session_token(char *token, int token_len);

// Enhanced logging with context (IP, port, username)
void log_event(const char *event_type, const char *username, const char *ip_addr, int port, const char *format, ...);

#endif // UTILS_H


//-------------------------------LLM CODE ENDS------------------------------------------------------------