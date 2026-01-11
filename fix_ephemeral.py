#!/usr/bin/env python3
"""
Script to convert remaining client.c functions to use ephemeral connections
"""

import re

# Read the file
with open('src/client.c', 'r') as f:
    content = f.read()

# Pattern to match the socket creation boilerplate for NM
nm_pattern = r'''    int nm_socket = socket\(AF_INET, SOCK_STREAM, 0\);
    if \(nm_socket < 0\) \{
        fprintf\(stderr, "Failed to create socket\\n"\);
        return -1;
    \}
    
    struct sockaddr_in nm_addr;
    nm_addr\.sin_family = AF_INET;
    nm_addr\.sin_port = htons\(g_client_state\.nm_port\);
    inet_pton\(AF_INET, g_client_state\.nm_ip, &nm_addr\.sin_addr\);
    
    if \(connect\(nm_socket, \(struct sockaddr \*\)&nm_addr, sizeof\(nm_addr\)\) < 0\) \{
        fprintf\(stderr, "Failed to connect to Name Server\\n"\);
        close\(nm_socket\);
        return -1;
    \}'''

# Replacement for NM connections
nm_replacement = '''    // Create ephemeral connection to NM
    int nm_socket = create_connection_to_nm();
    if (nm_socket < 0) {
        return -1;
    }'''

# Count and replace
count = content.count(nm_pattern)
content = content.replace(nm_pattern, nm_replacement)

print(f"Replaced {count} NM connection patterns")

# Pattern for SS connections (more generic)
ss_pattern = r'''    int ss_socket = socket\(AF_INET, SOCK_STREAM, 0\);
    if \(ss_socket < 0\) \{
        fprintf\(stderr, "Failed to create socket for SS.*?\\n"\);
        return -1;
    \}
    
    struct sockaddr_in ss_addr;
    ss_addr\.sin_family = AF_INET;
    ss_addr\.sin_port = htons\(ss_port\);
    inet_pton\(AF_INET, ss_ip, &ss_addr\.sin_addr\);
    
    if \(connect\(ss_socket, \(struct sockaddr \*\)&ss_addr, sizeof\(ss_addr\)\) < 0\) \{
        fprintf\(stderr, "Failed to connect to Storage Server.*?\\n".*?\);
        close\(ss_socket\);
        return -1;
    \}'''

# Write back
with open('src/client.c', 'w') as f:
    f.write(content)

print(f"Updated client.c successfully")
