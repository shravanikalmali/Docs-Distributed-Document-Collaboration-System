# Quick Reference: Command Implementation Checklist

## 🎯 Critical Path - Do These NOW

### ✅ 1. LIST Command (1 hour, 10 marks)

**Status**: Not implemented

**What it does**:
```
Client: LIST
-> user1
-> user2  
-> user3
```

**Implementation files**:
1. **client.c** - `execute_list()`
   - Create socket to NM
   - Send `REQ_LIST_USERS` 
   - Receive user list
   - Print formatted

2. **nameserver.c** - `handle_list_users()`
   - Lock `g_connected_clients_mutex`
   - Build response from `g_connected_clients[]`
   - Send back

3. **client.c** parse_and_execute_command()
   - Add case for "LIST"

**Code location**: Check `IMPLEMENTATION_SKELETONS.md` Section 4

---

### ✅ 2. STREAM Command (2 hours, 15 marks)

**Status**: Partially started, needs completion

**What it does**:
```
Client: STREAM file.txt
--- Streaming file.txt ---
word1 word2 word3 word4
(0.1s delay between words)
--- End of Stream ---
```

**Implementation files**:
1. **client.c** - `execute_stream()`
   - Request from NM (like READ)
   - Get SS location
   - Connect to SS
   - Receive words with delays
   - Print word-by-word

2. **storage.c** - `handle_ss_stream()`
   - Read file
   - Split into words
   - Send each word (RESP_OK)
   - Add 100ms delays between sends
   - Handle socket errors

3. **client.c** parse_and_execute_command()
   - Add case for "STREAM"

**Code location**: Check `IMPLEMENTATION_SKELETONS.md` Section 3

---

### ✅ 3. EXEC Command (2 hours, 15 marks)

**Status**: Not implemented

**What it does**:
```
File content: "echo Hello; ls -la"
Client: EXEC file.txt
Hello
file1.txt
file2.txt
...
```

**Implementation files**:
1. **client.c** - `execute_exec()`
   - Connect to NM
   - Send `REQ_EXEC`
   - Receive command output
   - Display to user

2. **nameserver.c** - `handle_exec()`
   - Find file in index
   - Check read permission
   - Connect to SS, read file
   - Execute with `popen()`
   - Capture output
   - Send to client

3. **client.c** parse_and_execute_command()
   - Add case for "EXEC"

**Code location**: Check `IMPLEMENTATION_SKELETONS.md` Section 6

---

### ✅ 4. ADDACCESS/REMACCESS (2 hours, 15 marks)

**Status**: Stub handlers only

**What it does**:
```
Client: ADDACCESS -R file.txt bob
-> Access granted successfully!

Client: INFO file.txt
-> Access: alice (RW), bob (R)

Client: REMACCESS file.txt bob
-> Access removed successfully!
```

**Implementation files**:
1. **client.c** - `execute_addaccess()` and `execute_remaccess()`
   - Parse permission type
   - Connect to NM
   - Send request
   - Display response

2. **nameserver.c** - `handle_addaccess()` and `handle_remaccess()`
   - Verify owner
   - Modify ACL array
   - Call `save_metadata_to_disk()`
   - Send response

3. **client.c** parse_and_execute_command()
   - Add cases for "ADDACCESS" and "REMACCESS"

**Code location**: Check `IMPLEMENTATION_SKELETONS.md` Section 5

---

## 🔧 Critical Fixes - Do These SOON

### 🔴 CRITICAL: WRITE Operation (Sentence Parsing)

**Status**: Partially working but broken for delimiters

**Problem**:
```
File content: "Hello. World!"
Current: Treats as ONE sentence
Expected: TWO sentences ["Hello.", "World!"]
```

**Implementation files**:
1. **storage.c** - `load_file_and_parse_sentences()`
   - Read file content
   - Split on `.`, `!`, `?` (even mid-word)
   - Return array of sentences

2. **storage.c** - `save_sentences_to_file()`
   - Join sentences
   - Write to file

3. **storage.c** - `build_sentence_from_operations()`
   - Apply word operations
   - Handle delimiter insertion (creates new sentences)

**Test**:
```
WRITE test.txt 0
> 1 Hello.
ETIRW
READ test.txt
-> "Hello."

WRITE test.txt 1
> 1 World!
ETIRW
READ test.txt
-> "Hello. World!"
```

**Code location**: Check `IMPLEMENTATION_SKELETONS.md` Section 1

---

### 🔴 UNDO Backup Mechanism (2 hours, 10 marks)

**Status**: Skeleton only

**What it does**:
```
1. WRITE creates backup (filename.undo)
2. UNDO restores from backup
3. Only last 1 change saved
```

**Implementation files**:
1. **storage.c** - `create_backup()`
   - Copy file to filename.undo
   - Before any write

2. **storage.c** - `restore_from_backup()`
   - Copy filename.undo back to file

3. **storage.c** - modify `handle_ss_write_lock()`
   - Add backup creation

**Test**:
```
CREATE file.txt
WRITE file.txt 0
> 1 hello
ETIRW
READ file.txt -> "hello"

UNDO file.txt
READ file.txt -> "" (empty)
```

**Code location**: Check `IMPLEMENTATION_SKELETONS.md` Section 2

---

## 📝 Where to Add Commands in Client Parser

### File: `src/client.c` - Function: `parse_and_execute_command()`

Add these cases:

```c
if (strcmp(token, "LIST") == 0) {
    execute_list();
    return 0;
}

if (strcmp(token, "STREAM") == 0) {
    char *filename_ptr = strtok(NULL, " ");
    if (filename_ptr) {
        char filename[256];
        strncpy(filename, filename_ptr, sizeof(filename) - 1);
        filename[sizeof(filename) - 1] = '\0';
        execute_stream(filename);
    }
    return 0;
}

if (strcmp(token, "EXEC") == 0) {
    char *filename_ptr = strtok(NULL, " ");
    if (filename_ptr) {
        char filename[256];
        strncpy(filename, filename_ptr, sizeof(filename) - 1);
        filename[sizeof(filename) - 1] = '\0';
        execute_exec(filename);
    }
    return 0;
}

if (strcmp(token, "ADDACCESS") == 0) {
    char *perm_ptr = strtok(NULL, " ");
    char *filename_ptr = strtok(NULL, " ");
    char *username_ptr = strtok(NULL, " ");
    if (perm_ptr && filename_ptr && username_ptr) {
        char perm[16], filename[256], username[MAX_USERNAME_LEN];
        strncpy(perm, perm_ptr, sizeof(perm) - 1);
        strncpy(filename, filename_ptr, sizeof(filename) - 1);
        strncpy(username, username_ptr, sizeof(username) - 1);
        execute_addaccess(perm, filename, username);
    }
    return 0;
}

if (strcmp(token, "REMACCESS") == 0) {
    char *filename_ptr = strtok(NULL, " ");
    char *username_ptr = strtok(NULL, " ");
    if (filename_ptr && username_ptr) {
        char filename[256], username[MAX_USERNAME_LEN];
        strncpy(filename, filename_ptr, sizeof(filename) - 1);
        strncpy(username, username_ptr, sizeof(username) - 1);
        execute_remaccess(filename, username);
    }
    return 0;
}
```

---

## 📦 Where to Add Handlers in NameServer

### File: `src/nameserver.c` - Function: `handle_nm_connection()`

In the switch statement, add these:

```c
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
```

---

## 📦 Where to Add Handlers in Storage Server

### File: `src/storage.c` - Function: `handle_ss_connection()`

In the switch statement (already partially there, ensure all cases are handled):

```c
case REQ_SS_STREAM:
    handle_ss_stream(payload, header.payload_length, client_socket);
    break;
```

---

## 🧪 Integration Test Commands

Run in order:

```bash
# Test 1: Basic operations (already working)
CREATE test1.txt
READ test1.txt
DELETE test1.txt

# Test 2: New commands
LIST
ADDACCESS -R test.txt user2
INFO test.txt
REMACCESS test.txt user2

# Test 3: Streaming
STREAM test.txt

# Test 4: Execution
EXEC commands.txt

# Test 5: Complex write
WRITE test.txt 0
> 1 Hello. World. How are you?
ETIRW
READ test.txt
UNDO test.txt
READ test.txt
```

---

## ✅ Completion Checklist

- [ ] LIST command implemented and tested
- [ ] STREAM command implemented and tested
- [ ] EXEC command implemented and tested
- [ ] ADDACCESS command implemented and tested
- [ ] REMACCESS command implemented and tested
- [ ] Sentence parsing fixed (. ! ? delimiters)
- [ ] UNDO backup mechanism implemented
- [ ] All commands added to client parser
- [ ] All handlers added to nameserver
- [ ] All handlers added to storage server
- [ ] End-to-end testing completed
- [ ] Code committed and pushed

---

## 🚀 Ready to Start?

1. Copy all functions from `IMPLEMENTATION_SKELETONS.md`
2. Add them to respective files
3. Add command handlers to parser
4. Test each one individually
5. Commit after each feature
6. Run full integration test

**Estimated time: 11-13 hours of focused work**
**Expected score improvement: +80 marks**

You've got this! 💪
