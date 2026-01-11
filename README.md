# Docs++ - Distributed Document Collaboration System

A simplified, shared document system with support for concurrency and access control, inspired by Google Docs. This is a course project for OS and Networks (OSN) implementing a distributed file system with multiple clients, a central Name Server, and distributed Storage Servers.

## Project Status: Phase 0 Complete ✅

**Milestone 1 Achieved**: Name Server, Storage Servers, and Client can register successfully.

---

## Table of Contents

1. [Overview](#overview)
2. [System Architecture](#system-architecture)
3. [Quick Start](#quick-start)
4. [Detailed Build Instructions](#detailed-build-instructions)
5. [Running the System](#running-the-system)
6. [Project Structure](#project-structure)
7. [Protocol Definition](#protocol-definition)
8. [Implementation Phases](#implementation-phases)
9. [Testing](#testing)
10. [Design Decisions](#design-decisions)

---

## Overview

Docs++ is a distributed file system that allows multiple users (clients) to concurrently read, write, and manage text files. The system is composed of:

- **Clients**: User interfaces for file operations (VIEW, READ, WRITE, DELETE, STREAM, etc.)
- **Name Server (NM)**: Central coordinator managing file locations and access control
- **Storage Servers (SS)**: Distributed file storage with concurrent access support

### Key Features

- **Concurrent Access**: Multiple clients can read/write simultaneously with sentence-level locking
- **Access Control**: Fine-grained permissions (read/write) per user per file
- **Persistence**: All files and metadata survive server restarts
- **Efficient Search**: O(1) file lookup using HashMap + O(1) caching with LRU
- **Streaming**: Word-by-word file delivery with configurable delays
- **Undo Support**: File-specific undo history (1 level)
- **Execution**: Execute shell commands from files

---

## System Architecture

### Component Interaction

```
┌──────────┐  REQ/RESP   ┌──────────────┐  CMD/ACK  ┌──────────────┐
│ Client 1 ├────────────→│              │←─────────→│ Storage Srv1 │
│          │             │  Name Server │           │              │
└──────────┘             │              │           └──────────────┘
                         │              │
┌──────────┐             │              │           ┌──────────────┐
│ Client 2 ├────────────→│              │←─────────→│ Storage Srv2 │
│          │             │              │           │              │
└──────────┘             └──────────────┘           └──────────────┘
                              ▲
                              │ (discovery & metadata)
                              │
```

### Message Flow Example: READ Operation

```
Client → NM: REQ_READ {username, filename}
NM → Client: RESP_OK {ss_ip, ss_client_port}
Client → SS: REQ_SS_READ {filename, session_token}
SS → Client: RESP_OK {file_content}
```

---

## Quick Start

### Prerequisites
- Linux/Unix environment
- GCC compiler with pthread support
- GNU Make

### Build

```bash
cd /path/to/course-project-blue-screen-of-death
make clean
make
```

This produces three executables:
- `nameserver` - Name Server
- `storage` - Storage Server (instantiated multiple times)
- `client` - Client

### Run (Example)

Open 4 terminals:

**Terminal 1: Start Name Server**
```bash
./nameserver 9999
```

**Terminal 2: Start Storage Server 1**
```bash
./storage ss1 127.0.0.1 9999 8000 ./ss1_storage
```

**Terminal 3: Start Storage Server 2**
```bash
./storage ss2 127.0.0.1 9999 8001 ./ss2_storage
```

**Terminal 4: Start Client**
```bash
./client 127.0.0.1 9999
# Enter username when prompted
```

### Test Milestone 1

```bash
./test_milestone1.sh
```

Expected output: All components register successfully with appropriate log messages.

---

## Detailed Build Instructions

### Step 1: Clone Repository

```bash
git clone <github-classroom-url>
cd course-project-blue-screen-of-death
```

### Step 2: Directory Structure

The project is organized as:
```
.
├── Makefile                   # Build configuration
├── .gitignore                 # Git ignore file
├── include/                   # Header files
│   ├── protocol.h             # Universal protocol definitions
│   ├── utils.h                # Logging & networking utilities
│   ├── nameserver.h           # Name Server data structures
│   └── storageserver.h        # Storage Server data structures
├── src/                       # Source files
│   ├── utils.c                # Logging & networking implementation
│   ├── nameserver.c           # Name Server
│   ├── storage.c              # Storage Server
│   └── client.c               # Client
├── build/                     # Compiled object files (created by make)
├── storage/                   # Default storage directory for files
├── README.md                  # This file
└── test_milestone1.sh         # Milestone 1 test script
```

### Step 3: Compilation

```bash
# Clean and rebuild
make distclean
make

# Or individual components
make nameserver
make storage
make client
```

### Step 4: Verify Build

```bash
ls -la nameserver storage client
# Should show all three executables
```

---

## Running the System

### 1. Start the Name Server

```bash
./nameserver [port]
# Default port: 9999
# Example:
./nameserver 9999
```

Expected output:
```
[TIMESTAMP] [INFO] Name Server starting on port 9999
[TIMESTAMP] [INFO] Name Server listening on port 9999
```

### 2. Start Storage Servers

Each Storage Server must connect to the Name Server and listen for client connections.

```bash
./storage <ss_id> <nm_ip> <nm_port> <ss_client_port> [storage_dir]
```

**Parameters:**
- `ss_id`: Unique identifier (e.g., "ss1", "ss2")
- `nm_ip`: IP of Name Server
- `nm_port`: Port of Name Server
- `ss_client_port`: Port for this SS to listen on (unique per SS)
- `storage_dir`: Optional directory for file storage (defaults to `./ss1_storage`)

**Example - Terminal 2:**
```bash
./storage ss1 127.0.0.1 9999 8000 ./ss1_storage
```

Expected output:
```
[TIMESTAMP] [INFO] Storage Server ss1 starting
[TIMESTAMP] [INFO] Registering with Name Server
[TIMESTAMP] [INFO] Successfully registered with Name Server
[TIMESTAMP] [INFO] Storage Server listening on port 8000
```

**Example - Terminal 3:**
```bash
./storage ss2 127.0.0.1 9999 8001 ./ss2_storage
```

### 3. Start Clients

```bash
./client <nm_ip> <nm_port>
```

**Parameters:**
- `nm_ip`: IP of Name Server
- `nm_port`: Port of Name Server

**Example - Terminal 4:**
```bash
./client 127.0.0.1 9999
```

Expected interaction:
```
Enter username: alice
Welcome, alice! You are now connected to the system.

Enter commands (type 'EXIT' to quit):
Available commands: VIEW, READ, CREATE, WRITE, DELETE, UNDO, INFO, STREAM, LIST, ADDACCESS, REMACCESS, EXEC

>
```

---

## Project Structure

### File Organization

```
include/
  protocol.h        # Command codes (REQ_*, RESP_*), message format, payload specs
  utils.h           # Logging, network send/recv, utility functions
  nameserver.h      # NM data structures: StorageServer, Client, FileInfo, FilePermission
  storageserver.h   # SS data structures: SentenceLock, WriteBuffer

src/
  utils.c           # Logging & networking implementation
  nameserver.c      # NM main loop, registration handlers, request routing
  storage.c         # SS main loop, registration with NM, client handlers
  client.c          # Client REPL, NM registration, command parsing
```

### Global Data Structures

**Name Server (Protected by mutexes):**
- `g_storage_servers[]` - List of registered Storage Servers
- `g_connected_clients[]` - List of registered Clients
- `g_file_index[]` - HashMap of filename → FileInfo*
- `g_file_cache` - LRU cache of recent file lookups

**Storage Server (Protected by mutexes):**
- `g_active_locks[]` - List of sentence locks
- `g_file_io_mutex` - Protects file I/O operations

---

## Protocol Definition

### Message Format (Critical!)

All messages follow a fixed-header + variable-payload format:

```
┌─────────────────────────────┐
│ HEADER (8 bytes)            │
├─────────────┬───────────────┤
│ Cmd Code    │ Payload Len   │
│ (4 bytes)   │ (4 bytes)     │
│ Network BO  │ Network BO    │
├─────────────────────────────┤
│ PAYLOAD (variable)          │
│ Fields separated by '|'     │
└─────────────────────────────┘
```

### Command Codes

**Registration:**
- `REQ_REGISTER_SS` (101): Storage Server registration with NM
- `REQ_REGISTER_CLIENT` (102): Client registration with NM

**Client to NM (File Operations):**
- `REQ_VIEW` (103): List accessible files
- `REQ_READ` (104): Initiate file read
- `REQ_CREATE` (105): Create new file
- `REQ_WRITE_LOCK` (106): Lock sentence for writing
- `REQ_UNDO` (107): Undo last change
- `REQ_INFO` (108): Get file metadata
- `REQ_DELETE` (109): Delete file
- `REQ_STREAM` (110): Stream file content
- `REQ_LIST_USERS` (111): List all users
- `REQ_ADDACCESS` (112): Grant access to user
- `REQ_REMACCESS` (113): Revoke access from user
- `REQ_EXEC` (114): Execute file as shell commands

**NM to SS (File Operations):**
- `REQ_SS_CREATE` (201): Create file on SS
- `REQ_SS_DELETE` (202): Delete file on SS
- `REQ_SS_READ` (203): Read file from SS
- `REQ_SS_WRITE_LOCK` (204): Acquire sentence lock on SS
- `REQ_SS_UPDATE_WORD` (205): Update word in sentence
- `REQ_SS_ETIRW` (206): End write operation
- `REQ_SS_STREAM` (207): Stream file content
- `REQ_SS_UNDO` (208): Undo last change
- `REQ_SS_INFO` (209): Get file metadata

### Response Codes

- `RESP_OK` (200): Success
- `RESP_ERR_FILE_NOT_FOUND` (404): File doesn't exist
- `RESP_ERR_UNAUTHORIZED` (403): Access denied
- `RESP_ERR_SENTENCE_LOCKED` (423): Sentence locked by another user
- `RESP_ERR_FILE_EXISTS` (409): File already exists
- `RESP_ERR_INVALID_SENTENCE_INDEX` (415): Sentence index out of range
- `RESP_ERR_INVALID_WORD_INDEX` (416): Word index out of range
- `RESP_ERR_INVALID_SESSION_TOKEN` (422): Invalid session token
- `RESP_ERR_SERVER_ERROR` (500): Internal server error
- `RESP_ERR_CONNECTION_LOST` (503): Connection lost
- `RESP_ERR_OPERATION_TIMEOUT` (504): Operation timed out

### Payload Examples

**REQ_REGISTER_SS:**
```
Payload: "192.168.1.100|9999|8000|file1.txt,file2.txt|"
         ^IP            ^NM   ^Client ^Files (comma-separated)
                        port  port
```

**REQ_WRITE_LOCK:**
```
Payload: "alice|document.txt|0|"
         ^User ^Filename     ^Sentence index
```

**REQ_SS_UPDATE_WORD:**
```
Payload: "document.txt|2|hello|token123abc|"
         ^Filename    ^Word ^Content ^Session token
                      index
```

---

## Implementation Phases

### ✅ Phase 0: Blueprint & Setup (COMPLETE)
- [x] Protocol definition (protocol.h)
- [x] Data structures (nameserver.h, storageserver.h)
- [x] Network utilities (utils.c)
- [x] Skeleton implementations (nameserver.c, storage.c, client.c)
- [x] Makefile
- [x] Milestone 1: Registration test

### 📋 Phase 1: File Operations (NEXT)
- [ ] CREATE operation on SS (file creation on disk)
- [ ] READ operation (retrieve file from SS)
- [ ] File metadata storage (.meta, .acl files)
- [ ] DELETE operation (file removal)
- Milestone 2: Basic file CRUD

### 📋 Phase 2: Concurrent Write & Locking
- [ ] Sentence-level locking on SS
- [ ] WRITE_LOCK / UPDATE_WORD / ETIRW flow
- [ ] Temporary swap file strategy
- [ ] Undo history management
- Milestone 3: Concurrent write test

### 📋 Phase 3: Advanced Features
- [ ] STREAM operation (word-by-word delivery)
- [ ] EXEC operation (command execution on NM)
- [ ] Access control enforcement
- [ ] VIEW -l (long format listing)
- Milestone 4: All user functionalities

### 📋 Phase 4: System Requirements
- [ ] Efficient search (HashMap + Trie)
- [ ] LRU caching
- [ ] Logging to terminal + file
- [ ] Error handling & universal error codes
- Milestone 5: System requirements test

### 📋 Phase 5: Bonus Features
- [ ] Folder hierarchy (CREATEFOLDER, MOVE, VIEWFOLDER)
- [ ] Checkpoints (CHECKPOINT, REVERT)
- [ ] Access requests (REQUEST, APPROVE, DENY)
- [ ] Replication & fault tolerance
- [ ] Unique factor (innovation)

### 📋 Phase 6: Final Polish & Delivery
- [ ] Load testing (concurrent clients)
- [ ] Edge case handling
- [ ] Documentation & comments
- [ ] Demo script
- [ ] README & setup instructions

---

## Testing

### Automated Tests

Run Milestone 1 test:
```bash
./test_milestone1.sh
```

This script:
1. Cleans old logs and artifacts
2. Starts Name Server
3. Starts 2 Storage Servers
4. Starts 1 Client
5. Verifies registration in logs

### Manual Testing

**Test 1: Register Multiple Clients**

Terminal 2 & 3: Start two separate clients
```bash
./client 127.0.0.1 9999  # Terminal 2
./client 127.0.0.1 9999  # Terminal 3
```

Check Name Server log:
```bash
tail -f nameserver.log | grep "Client registered"
```

**Test 2: Dynamic Storage Server Addition**

With NM and one SS running, start a second SS:
```bash
./storage ss3 127.0.0.1 9999 8002 ./ss3_storage
```

Verify in Name Server log:
```bash
tail nameserver.log | grep "ss3"
```

### Log Files

- `nameserver.log` - Name Server operations
- `storage_ss1.log`, `storage_ss2.log`, etc. - Storage Server operations
- `client.log` - Client operations

### Debugging

Enable verbose output:
```bash
tail -f nameserver.log
tail -f storage_ss1.log
tail -f client.log
```

---

## Design Decisions

### 1. Fixed-Header Message Format

**Why:** Eliminates ambiguity in message parsing. Always read 8 bytes, then exactly `payload_length` bytes.

**Trade-off:** Slightly more overhead vs. simplicity and robustness.

### 2. Sentence-Level Locking

**Why:** Allows concurrent writes to different sentences while maintaining consistency.

**Trade-off:** Complex index management when sentences change size (mitigated by temporary swap files).

### 3. Temporary Swap Files

**Why:** Ensures atomic writes and easy recovery from crashes mid-write.

**Trade-off:** Extra I/O. Acceptable given reliability requirements.

### 4. Asynchronous Replication (Bonus)

**Why:** Non-blocking writes improve client latency.

**Trade-off:** Possible data loss if NM crashes before replication completes. Acceptable for MVP.

### 5. LRU Caching

**Why:** Reduces Name Server lookup latency for repeated file accesses.

**Trade-off:** Memory overhead. Manageable with configurable cache size.

### 6. Execution on Name Server (EXEC)

**Why:** Simplifies client implementation; centralized command execution.

**Trade-off:** Security risk (arbitrary shell access). Acceptable for educational MVP.

---

## Compilation Warnings

Current warnings are all for unused parameters in stub functions. These will disappear as implementations are completed.

```bash
make clean && make 2>&1 | grep -i warning | wc -l
# Should show ~20+ warnings for stubs
```

---

## Known Limitations (Phase 0)

1. No file operations yet (stub handlers only)
2. No locking/concurrency (not needed until Phase 2)
3. No persistence (files not created on disk)
4. No access control enforcement (ACLs stored but not checked)
5. Client REPL is very basic (command parsing only)
6. No error recovery or retry logic

These will be addressed in subsequent phases.

---

## Next Steps

1. **Implement Phase 1: File Operations**
   - Add file creation/deletion to Storage Server
   - Test CREATE and DELETE commands

2. **Implement Phase 2: Concurrent Write**
   - Add sentence locking
   - Implement WRITE/UPDATE/ETIRW flow

3. **Integrate with CI/CD** (if available)
   - Automated build and test on each commit

---

## Contributing

- Follow the existing code style (K&R with modifications)
- Add comments for complex logic
- Update this README when adding major features
- Test thoroughly before pushing

---

## License

Educational project for OSN course. All rights reserved.

---

## Contact & Support

For questions or issues, refer to the course TA doubts document

---

**Last Updated:** November 5, 2025  
**Status:** Phase 0 Complete ✅ | Milestone 1 Passed ✅

