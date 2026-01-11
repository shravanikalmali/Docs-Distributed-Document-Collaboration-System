//----------------------------------------------------LLM CODE BEGINS----------------------------------------------------------
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <arpa/inet.h>
#include <unistd.h>
#include <pthread.h>
#include <stdarg.h>
#include <errno.h>
#include <sys/socket.h>
#include <sys/time.h>
#include "utils.h"

/* ============================================================================
   GLOBAL STATE
   ============================================================================ */

FILE *g_log_file = NULL;
pthread_mutex_t g_log_mutex = PTHREAD_MUTEX_INITIALIZER;

/* ============================================================================
   LOGGING IMPLEMENTATION
   ============================================================================ */

void init_logging(const char *log_filename) {
    g_log_file = fopen(log_filename, "a");
    if (!g_log_file) {
        fprintf(stderr, "Failed to open log file: %s\n", log_filename);
        exit(EXIT_FAILURE);
    }
}

void close_logging() {
    if (g_log_file) {
        fclose(g_log_file);
        g_log_file = NULL;
    }
}

void log_message(LogLevel level, const char *format, ...) {
    if (!g_log_file) return;
    
    pthread_mutex_lock(&g_log_mutex);
    
    const char *level_str;
    switch (level) {
        case LOG_DEBUG:
            level_str = "DEBUG";
            break;
        case LOG_INFO:
            level_str = "INFO";
            break;
        case LOG_WARN:
            level_str = "WARN";
            break;
        case LOG_ERROR:
            level_str = "ERROR";
            break;
        default:
            level_str = "UNKNOWN";
    }
    
    char timestamp[32];
    get_timestamp_string(timestamp, sizeof(timestamp));
    
    fprintf(g_log_file, "[%s] [%s] ", timestamp, level_str);
    fprintf(stdout, "[%s] [%s] ", timestamp, level_str);
    
    va_list args, args_copy;
    va_start(args, format);
    va_copy(args_copy, args);
    vfprintf(g_log_file, format, args);
    vfprintf(stdout, format, args_copy);
    va_end(args);
    va_end(args_copy);
    
    fprintf(g_log_file, "\n");
    fprintf(stdout, "\n");
    fflush(g_log_file);
    fflush(stdout);
    
    pthread_mutex_unlock(&g_log_mutex);
}

void log_request(const char *component, const char *source_ip, int source_port, 
                 const char *username, int command_code, const char *payload) {
    char timestamp[32];
    get_timestamp_string(timestamp, sizeof(timestamp));
    
    log_message(LOG_INFO, 
                "[REQ] %s: [%s:%d] [%s] CMD=%d PAYLOAD=%s",
                component, source_ip, source_port, username ? username : "N/A", 
                command_code, payload ? payload : "");
}

void log_response(const char *component, const char *dest_ip, int dest_port, 
                  int response_code, const char *details) {
    log_message(LOG_INFO,
                "[RESP] %s: [%s:%d] CODE=%d DETAILS=%s",
                component, dest_ip, dest_port, response_code, details ? details : "");
}

/* ============================================================================
   NETWORK UTILITIES
   ============================================================================ */

/* Helper function to ensure all bytes are sent (handles partial sends) */
static int send_all(int socket, const void *buffer, size_t length, int flags) {
    const char *ptr = (const char *)buffer;
    size_t remaining = length;
    
    while (remaining > 0) {
        ssize_t sent = send(socket, ptr, remaining, flags);
        if (sent < 0) {
            if (errno == EINTR) {
                // Interrupted by signal, try again
                continue;
            }
            // Actual error
            return -1;
        }
        if (sent == 0) {
            // Connection closed
            return -1;
        }
        ptr += sent;
        remaining -= sent;
    }
    return 0; // Success - all bytes sent
}

int send_message(int socket_fd, int command_code, const char *payload) {
    if (socket_fd < 0) {
        printf("SEND_DEBUG: ERROR - Invalid socket fd\n"); fflush(stdout);
        return -1;
    }
    
    MessageHeader header;
    header.command_code = htonl(command_code);
    header.payload_length = htonl(payload ? strlen(payload) : 0);
    
    printf("SEND_DEBUG: Sending message - command=%d, payload_len=%zu, socket_fd=%d\n", command_code, payload ? strlen(payload) : 0, socket_fd); fflush(stdout);
    
    // Send header with send_all to handle partial sends
    printf("SEND_DEBUG: About to send header...\n"); fflush(stdout);
    if (send_all(socket_fd, &header, sizeof(MessageHeader), MSG_NOSIGNAL) < 0) {
        printf("SEND_DEBUG: ERROR - Failed to send header\n"); fflush(stdout);
        return -1;
    }
    printf("SEND_DEBUG: Header sent successfully\n"); fflush(stdout);
    
    // Send payload with send_all to handle partial sends
    if (payload && strlen(payload) > 0) {
        int payload_len = strlen(payload);
        printf("SEND_DEBUG: About to send payload, length=%d\n", payload_len); fflush(stdout);
        printf("SEND_DEBUG: Payload content: '%.*s'\n", payload_len, payload); fflush(stdout);
        
        if (send_all(socket_fd, payload, payload_len, MSG_NOSIGNAL) < 0) {
            printf("SEND_DEBUG: ERROR - Failed to send payload\n"); fflush(stdout);
            return -1;
        }
        printf("SEND_DEBUG: Payload sent successfully\n"); fflush(stdout);
    }
    
    printf("SEND_DEBUG: Message sent successfully\n"); fflush(stdout);
    return 0;
}

int recv_message_header(int socket_fd, MessageHeader *header) {
    if (socket_fd < 0 || !header) {
        return -1;
    }
    
    int received = recv(socket_fd, header, sizeof(MessageHeader), 0);
    if (received != sizeof(MessageHeader)) {
        return -1;
    }
    
    // Convert from network byte order
    header->command_code = ntohl(header->command_code);
    header->payload_length = ntohl(header->payload_length);
    
    return 0;
}

int recv_message_payload(int socket_fd, char *payload, int payload_length) {
    if (socket_fd < 0 || !payload || payload_length <= 0) {
        return -1;
    }
    
    int total_received = 0;
    while (total_received < payload_length) {
        int received = recv(socket_fd, payload + total_received, 
                           payload_length - total_received, 0);
        if (received <= 0) {
            return -1;
        }
        total_received += received;
    }
    
    payload[payload_length] = '\0';
    return 0;
}

int recv_message(int socket_fd, MessageHeader *header, char **payload) {
    if (socket_fd < 0 || !header || !payload) {
        return -1;
    }
    
    // Receive header
    if (recv_message_header(socket_fd, header) != 0) {
        return -1;
    }
    
    // Allocate payload
    if (header->payload_length > 0) {
        *payload = (char *)malloc(header->payload_length + 1);
        if (!*payload) {
            return -1;
        }
        
        if (recv_message_payload(socket_fd, *payload, header->payload_length) != 0) {
            free(*payload);
            *payload = NULL;
            return -1;
        }
    } else {
        *payload = (char *)malloc(1);
        (*payload)[0] = '\0';
    }
    
    return 0;
}

/* ============================================================================
   UTILITY FUNCTIONS
   ============================================================================ */

void get_timestamp_string(char *buffer, int buffer_len) {
    time_t now = time(NULL);
    struct tm *timeinfo = localtime(&now);
    strftime(buffer, buffer_len, "%Y-%m-%d %H:%M:%S", timeinfo);
}

void generate_session_token(char *token, int token_len) {
    static unsigned long counter = 0;
    time_t now = time(NULL);
    snprintf(token, token_len, "%ld_%lu_%d", now, counter++, rand());
}

/* Enhanced logging with context (IP, port, username) */
void log_event(const char *event_type, const char *username, const char *ip_addr, int port, const char *format, ...) {
    if (!g_log_file) return;
    
    pthread_mutex_lock(&g_log_mutex);
    
    char timestamp[32];
    get_timestamp_string(timestamp, sizeof(timestamp));
    
    // Format: [TIMESTAMP] [EVENT_TYPE] [IP:PORT] [USERNAME] message
    fprintf(g_log_file, "[%s] [%s] [%s:%d] [%s] ", 
            timestamp, event_type, ip_addr ? ip_addr : "N/A", port, username ? username : "N/A");
    
    va_list args;
    va_start(args, format);
    vfprintf(g_log_file, format, args);
    va_end(args);
    
    fprintf(g_log_file, "\n");
    fflush(g_log_file);
    
    pthread_mutex_unlock(&g_log_mutex);
}

/* ============================================================================
   PACKET LOSS HANDLING (Retry & Timeout Logic)
   ============================================================================ */

/**
 * send_message_with_retry: Send message with retry logic for packet loss
 * 
 * @param socket_fd: Socket file descriptor
 * @param command_code: Command code to send
 * @param payload: Payload string (can be NULL)
 * @param max_retries: Maximum number of retry attempts
 * @return 0 on success, -1 on failure after all retries
 */
int send_message_with_retry(int socket_fd, int command_code, const char *payload, int max_retries) {
    int retries = 0;
    
    while (retries < max_retries) {
        // Attempt to send the message
        int result = send_message(socket_fd, command_code, payload);
        
        if (result == 0) {
            // Success
            if (retries > 0) {
                log_message(LOG_INFO, "Message sent successfully after %d retries", retries);
            }
            return 0;
        }
        
        // Failed - log and retry
        retries++;
        if (retries < max_retries) {
            log_message(LOG_WARN, "Send failed (attempt %d/%d), retrying...", retries, max_retries);
            usleep(500000); // Wait 500ms before retry
        }
    }
    
    log_message(LOG_ERROR, "Send failed after %d retries", max_retries);
    return -1;
}

/**
 * recv_message_with_timeout: Receive message with timeout for packet loss handling
 * 
 * @param socket_fd: Socket file descriptor
 * @param header: Pointer to MessageHeader structure to fill
 * @param payload: Pointer to payload pointer (allocated by function)
 * @param timeout_seconds: Timeout in seconds
 * @return 0 on success, -1 on timeout or error
 */
int recv_message_with_timeout(int socket_fd, MessageHeader *header, char **payload, int timeout_seconds) {
    if (socket_fd < 0 || !header || !payload) {
        return -1;
    }
    
    // Set socket timeout using setsockopt
    struct timeval tv;
    tv.tv_sec = timeout_seconds;
    tv.tv_usec = 0;
    
    if (setsockopt(socket_fd, SOL_SOCKET, SO_RCVTIMEO, (const char*)&tv, sizeof(tv)) < 0) {
        log_message(LOG_WARN, "Failed to set socket timeout");
        // Continue anyway - not critical
    }
    
    // Use standard recv_message
    int result = recv_message(socket_fd, header, payload);
    
    if (result != 0) {
        if (errno == EAGAIN || errno == EWOULDBLOCK) {
            log_message(LOG_WARN, "Receive timeout after %d seconds", timeout_seconds);
        } else {
            log_message(LOG_ERROR, "Receive failed: %s", strerror(errno));
        }
        return -1;
    }
    
    return 0;
}

//---------------------------------------------------LLM CODE ENDS------------------------------------------------

