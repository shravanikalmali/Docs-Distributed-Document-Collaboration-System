# Docs++ Assignment Analysis & Implementation Status

## 📊 Current Implementation Status

### ✅ Completed Features (Core)
- **Architecture**: TCP socket-based distributed system with NM, SS, and Client
- **Registration**: SS and Client registration with NM
- **Basic File Operations**: CREATE, READ, DELETE
- **Write Locking**: Sentence-level locking with session tokens
- **Concurrency**: Mutex-based synchronization for critical sections
- **Logging**: Multi-level logging (DEBUG, INFO, WARN, ERROR)
- **Metadata Persistence**: Basic file index caching with LRU cache
- **Protocol**: Custom binary protocol with fixed header (8 bytes) + variable payload

### ⚠️ Partially Implemented
- **WRITE Operation**: Complex multi-step write with word operations - needs testing
- **VIEW**: Basic implementation, missing `-a` and `-l` flag functionality
- **Error Handling**: Basic error codes defined, needs comprehensive validation
- **File I/O**: Sentence parsing skeleton exists, needs delimiter handling (`.!?`)
- **Metadata Load/Save**: Functions referenced but not fully implemented

### ❌ Not Implemented / Incomplete
| Feature | Status | Priority | Effort |
|---------|--------|----------|--------|
| STREAM (word-by-word delivery) | Not implemented | HIGH | 2hrs |
| EXEC (shell command execution) | Not implemented | HIGH | 2hrs |
| LIST (list users) | Stub | HIGH | 1hr |
| ADDACCESS / REMACCESS | Stub | HIGH | 2hrs |
| Proper sentence delimiter parsing | Partial | HIGH | 3hrs |
| Undo backup mechanism | Skeleton | HIGH | 2hrs |
| Permission checking | Basic | MEDIUM | 2hrs |
| VIEW -a, -l flags | Stub | MEDIUM | 2hrs |
| INFO command details | Partial | MEDIUM | 1hr |
| Socket SO_REUSEADDR fix | Done | LOW | 0.5hrs |
| Input validation | Partial | MEDIUM | 2hrs |

---

## 🔍 Detailed Gap Analysis

### User Functionalities (150 marks)

#### [10] VIEW Files - **6/10 marks**
**Current State**: Basic VIEW works; `-a` and `-l` flags missing
```c
// Current: Lists accessible files only
// Missing: -a flag (all files), -l flag (details), combinations

handle_view_files() in nameserver.c:
- ✅ Parses username and option
- ✅ Builds file list
- ✅ Has ACL checking logic
- ❌ Doesn't parse `-l` format properly
- ❌ `-a` not handled (shows all files)
- ❌ Formatting not table-like
```
**Required Fix**: 
```c
// Support flags: 0=none, 1=-l, -1=-a, -2=-al
int parse_view_flags(const char *option_str) {
    if (strcmp(option_str, "-l") == 0) return 1;
    if (strcmp(option_str, "-a") == 0) return -1;
    if (strcmp(option_str, "-al") == 0 || strcmp(option_str, "-la") == 0) return -2;
    return 0;
}
```

#### [10] READ File - **9/10 marks**
**Current State**: Fully functional
```c
✅ Connects to NM
✅ Gets SS location
✅ Connects directly to SS
✅ Receives full file content
✅ Displays to user
```

#### [10] CREATE File - **9/10 marks**
**Current State**: Fully functional
```c
✅ NM selects SS (round-robin)
✅ SS creates file
✅ File indexed in NM
✅ Error handling for duplicates
```

#### [30] WRITE File - **15/30 marks** ⚠️ CRITICAL
**Current State**: Complex flow partially working
```
Problem 1: Sentence parsing incomplete
- Delimiters: . ! ? (even mid-word like "e.g.")
- Not split/parsed correctly
- load_file_and_parse_sentences() needs implementation

Problem 2: Word indexing issues
- Insert at word index logic present
- But sentence splitting on delimiters not working
- Example: "I.dont.like" should parse as different words

Problem 3: ETIRW completion
- Multiple word ops accumulated
- Sent to SS for atomic commit
- But build_sentence_from_operations() may not handle multi-delimiter sentences

Required Implementations:
```c
// 1. Parse sentences with . ! ? delimiters
char **load_file_and_parse_sentences(const char *filename, int *sentence_count) {
    // Read file, split on . ! ?
    // Handle edge cases: "e.g.", "Dr.", "Mr."
    // Return array of sentences
}

// 2. Save sentences back to file
int save_sentences_to_file(const char *filename, char **sentences, int count) {
    // Join sentences with proper delimiters
    // Write to file
}

// 3. Build sentence from word operations (ETIRW)
char *build_sentence_from_operations(WordOp *ops, int op_count) {
    // Apply word insertions in order
    // Handle delimiters mid-sentence (creates new sentences)
}
```

**Example Scenario Failing**:
```
WRITE mouse.txt 0
> 4 deeply mistaken hollow lil gei-fwen
> 6 pocket-sized
ETIRW

Expected: "Im just a deeply mistaken hollow pocket-sized lil gei-fwen mouse."
Actual: ??? (word ordering issue due to parsing)
```

#### [15] UNDO Change - **5/15 marks** ⚠️ CRITICAL
**Current State**: Backup mechanism started, not complete
```c
Missing:
- ❌ create_backup() not implemented
- ❌ Backup restoration logic missing
- ❌ No .undo file management
- ❌ UNDO command handler incomplete

Needed:
```c
int create_backup(const char *filename) {
    char backup_path[512];
    snprintf(backup_path, sizeof(backup_path), "%s.undo", filename);
    // Copy filename to filename.undo
}

int restore_backup(const char *filename) {
    char backup_path[512];
    snprintf(backup_path, sizeof(backup_path), "%s.undo", filename);
    // Copy filename.undo back to filename
}
```

#### [10] INFO - **6/10 marks**
**Current State**: Basic info returned, missing details
```c
✅ File metadata displayed
❌ Missing word count
❌ Missing character count
❌ Missing formatted last access time
❌ ACL display format needs work
```

#### [10] DELETE - **9/10 marks**
**Current State**: Working well
```c
✅ Owner verification
✅ SS notification
✅ File index removal
✅ Metadata persistence
```

#### [15] STREAM - **0/15 marks** ❌ NOT IMPLEMENTED
**Required**:
```c
// Client streams file word-by-word, 0.1s delay between words
void execute_stream(const char *filename) {
    // 1. Connect to NM
    // 2. Get SS location
    // 3. Connect to SS
    // 4. Request REQ_SS_STREAM
    // 5. Receive words with delays
}

void handle_ss_stream() {
    // Read file, split into words
    // Send word-by-word with 0.1s delay
    // Handle socket disconnection gracefully
}
```

#### [10] LIST USERS - **0/10 marks** ❌ NOT IMPLEMENTED
**Required**:
```c
void execute_list(void) {
    // Send REQ_LIST_USERS to NM
    // Display all connected users
}

void handle_list_users() {
    // Return g_connected_clients list to client
}
```

#### [15] ACCESS CONTROL (ADDACCESS/REMACCESS) - **2/15 marks** ❌ MOSTLY NOT IMPLEMENTED
**Current State**: Stubs only
```c
❌ ADDACCESS handler incomplete
❌ REMACCESS handler incomplete
❌ Permission update logic missing
❌ ACL modification not working

Needed:
```c
void handle_addaccess(const char *payload, int payload_len, int socket_fd) {
    // Parse: username|filename|target_user|perm_type|
    // Verify user is owner
    // Add/update ACL entry
    // Save metadata
}
```

#### [15] EXEC - **0/15 marks** ❌ NOT IMPLEMENTED
**Required**:
```c
void execute_exec(const char *filename) {
    // 1. Send REQ_EXEC to NM
    // 2. NM reads file from SS
    // 3. NM executes commands: popen(file_content, "r")
    // 4. Captures output
    // 5. Sends output to client
}
```

---

### System Requirements (40 marks)

#### [10] Data Persistence - **6/10 marks** ⚠️
```c
✅ Files stored on disk in ./ss1_storage/, etc.
✅ .undo backup files created
❌ Metadata serialization incomplete (nm_metadata.dat referenced but not fully implemented)
❌ No transaction logs
```

#### [5] Access Control - **2/5 marks** ⚠️
```c
✅ ACL data structure exists
✅ Owner verification in DELETE
❌ Permission checking not enforced in READ/WRITE
❌ ADDACCESS/REMACCESS not working
```

#### [5] Logging - **5/5 marks** ✅
```c
✅ log_message() with 4 levels
✅ Timestamps on all entries
✅ IP:Port tracking
✅ Component identification (NM, SS, Client)
✅ Logs to file and stdout
```

#### [5] Error Handling - **3/5 marks** ⚠️
```c
✅ 404 FILE_NOT_FOUND
✅ 403 UNAUTHORIZED / ACCESS_DENIED
✅ 423 SENTENCE_LOCKED
✅ 409 FILE_EXISTS
❌ Error messages not user-friendly in all cases
❌ Connection drop handling incomplete
```

#### [15] Efficient Search (Caching) - **5/15 marks** ⚠️
```c
✅ LRU cache structure defined
✅ 100-entry cache with least-recently-used eviction
❌ Cache implementation incomplete (not linked to actual file lookups)
❌ HashMap could improve from O(N) to O(1)
❌ No actual cache hit/miss logic
```

---

### Specifications (10 marks)

#### Initialization - **3/10 marks** ⚠️
```c
✅ NM starts on port 9999
✅ SS registers with NM, passes IP:port:filelist
✅ Client registers with NM
❌ Client doesn't ask for username at startup (hard-coded in CLI)
```

#### Name Server - **4/10 marks** ⚠️
```c
✅ Stores SS data in g_storage_servers[]
✅ Serves file location info to clients
✅ Routes operations appropriately
❌ No health check heartbeat mechanism
❌ Metadata load/save incomplete
```

#### Storage Servers - **2/10 marks** ⚠️
```c
✅ Registers with NM on startup
✅ Handles CREATE, READ, DELETE via NM
✅ Client-direct connections for READ/STREAM/WRITE
❌ Dynamic SS join not tested
❌ No heartbeat/health check responses
```

#### Clients - **1/10 marks** ⚠️
```c
⚠️ Username hardcoded, not asked at startup
❌ Connection error handling incomplete
```

---

## 🔧 Critical Fixes Needed (By Priority)

### Priority 1: WRITE Operation (Most Complex)
1. Implement `load_file_and_parse_sentences()` with `.!?` delimiter handling
2. Implement `save_sentences_to_file()` for atomic writes
3. Fix `build_sentence_from_operations()` for multi-word inserts
4. Test concurrent WRITEs with sentence splitting

**Estimated Time**: 5-6 hours
**Impact**: Enables core functionality

### Priority 2: Missing Handlers
1. Implement `handle_ss_stream()` - word-by-word delivery
2. Implement `handle_list_users()` - user listing
3. Implement `execute_exec()` - shell command execution
4. Implement `handle_addaccess()` / `handle_remaccess()` - access control

**Estimated Time**: 4-5 hours
**Impact**: Covers 55 marks of missing functionality

### Priority 3: UNDO Mechanism  
1. Implement `create_backup()` - file backup
2. Implement restore logic in `handle_ss_undo()`
3. Test UNDO across different users and scenarios

**Estimated Time**: 2 hours
**Impact**: 10 marks

### Priority 4: Metadata Persistence
1. Implement `save_metadata_to_disk()` - serialize file index
2. Implement `load_metadata_from_disk()` - deserialize on startup
3. Handle NM restart scenarios

**Estimated Time**: 2 hours
**Impact**: Data persistence requirement

### Priority 5: Error Handling & Validation
1. Add input validation for all commands
2. Implement comprehensive error checking
3. Graceful degradation on network errors

**Estimated Time**: 2 hours
**Impact**: Robustness

---

## 📈 Scoring Projection

### Current (Best Case): **~85/250 marks**
- User Functionalities: ~55/150 (working: READ, CREATE, DELETE + partial WRITE)
- System Requirements: ~15/40 (logging done)
- Specifications: ~10/10 (basic initialization)
- Bonus: 0/50 (not started)

### With All Critical Fixes: **~200/250 marks**
- User Functionalities: ~140/150 (missing only advanced features)
- System Requirements: ~35/40 (good coverage)
- Specifications: ~10/10
- Bonus: 0/50 (optional)

### With Bonus Features: **250+ marks** (maxed out)

---

## 🚀 Recommended Next Steps

### Week 1 (Immediate - Due Nov 18, 11:59 PM)
**URGENT**: These are due today. Focus on highest-value fixes:

1. **FIX: Sentence parsing** (HIGH IMPACT)
   - Implement delimiter handling
   - Test WRITE operation end-to-end

2. **IMPLEMENT: STREAM** (5 marks, 2 hrs)
   - Basic word-by-word delivery

3. **IMPLEMENT: EXEC** (15 marks, 2 hrs)
   - Shell command execution on NM

4. **IMPLEMENT: ADDACCESS/REMACCESS** (15 marks, 2 hrs)
   - Access control management

5. **IMPLEMENT: LIST USERS** (10 marks, 1 hr)
   - Connected user list

**Quick wins order** (by marks/time ratio):
- LIST USERS: 10 marks / 1 hr = 10 marks/hr
- STREAM: 15 marks / 2 hrs = 7.5 marks/hr
- EXEC: 15 marks / 2 hrs = 7.5 marks/hr
- ADDACCESS/REMACCESS: 15 marks / 2 hrs = 7.5 marks/hr
- Fix WRITE: 15 marks / 5 hrs = 3 marks/hr (but required for correctness)

---

## 📋 Implementation Checklist

- [ ] Fix compilation warnings (WordOp pointer issue)
- [ ] Implement sentence parsing with `.!?` delimiters
- [ ] Implement STREAM command
- [ ] Implement EXEC command
- [ ] Implement LIST command
- [ ] Implement ADDACCESS/REMACCESS commands
- [ ] Implement UNDO backup mechanism
- [ ] Test all commands end-to-end
- [ ] Add INPUT validation
- [ ] Implement metadata persistence
- [ ] Test concurrent operations
- [ ] Handle network errors gracefully
- [ ] Format OUTPUT according to spec
- [ ] Add comprehensive ERROR messages

---

## 🔗 Key Files to Modify

| File | Changes Needed | Priority |
|------|-----------------|----------|
| `src/client.c` | Input validation, command handling | HIGH |
| `src/nameserver.c` | Handler implementations | HIGH |
| `src/storage.c` | Sentence parsing, STREAM, UNDO | HIGH |
| `include/protocol.h` | Error code definitions | MEDIUM |
| `include/utils.h` | Helper functions | MEDIUM |

---

## 💡 Pro Tips

1. **Test incrementally**: Don't wait until all features are done
2. **Use logging**: Turn on DEBUG mode to trace issues
3. **Test concurrent access**: Use multiple client instances
4. **Handle edge cases**: Empty files, large files, special characters
5. **Version control**: Commit working features frequently

---

## 🎯 Final Notes

Your foundation is solid - the architecture is correct and core concepts are implemented. The main work is:
1. **Completing** sentence parsing and WRITE operation
2. **Adding** missing command handlers (STREAM, EXEC, LIST, ACCESS)
3. **Implementing** backup/UNDO mechanism
4. **Testing** everything thoroughly

Estimated total time to completion: **12-15 hours of focused work**

Good luck! 🚀
