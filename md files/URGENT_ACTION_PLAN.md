# 🚀 URGENT ACTION PLAN - Due Nov 18, 11:59 PM

**Status**: Deadline is TODAY. Focus on highest-impact implementations first.

---

## ⏱️ Time Breakdown (Assuming 6-8 hours available)

| Task | Marks | Time | Priority | Effort |
|------|-------|------|----------|--------|
| LIST USERS | 10 | 1 hr | CRITICAL | Easy |
| STREAM | 15 | 2 hrs | CRITICAL | Medium |
| EXEC | 15 | 2 hrs | CRITICAL | Medium |
| ADDACCESS/REMACCESS | 15 | 2 hrs | CRITICAL | Medium |
| Fix WRITE (sentence parsing) | 15 | 3 hrs | HIGH | Hard |
| UNDO backup | 10 | 2 hrs | HIGH | Medium |
| INPUT validation | 5 | 1 hr | MEDIUM | Easy |
| **TOTAL** | **85** | **13 hrs** | - | - |

---

## 📋 DO THIS FIRST (Next 2 Hours) - 25 Marks

### Task 1.1: LIST USERS (10 marks, 1 hour) ⭐ EASIEST

**Why**: Simplest implementation, easy wins.

```bash
# Steps:
1. In client.c: Add execute_list() function
2. In nameserver.c: Implement handle_list_users()
3. Test: CLIENT> LIST
```

**Files to edit**:
- `src/client.c` - Add `execute_list()` (copy from IMPLEMENTATION_SKELETONS.md)
- `src/nameserver.c` - Add `handle_list_users()` (copy from IMPLEMENTATION_SKELETONS.md)
- `src/client.c` parse_and_execute_command() - Add `LIST` case

**Test**:
```
Client 1: LIST
-> user1
-> user2
-> user3
```

### Task 1.2: STREAM (15 marks, 1.5 hours) ⭐ HIGH VALUE

**Why**: 15 marks for medium effort, enables streaming functionality.

```bash
# Steps:
1. In client.c: Add execute_stream()
2. In storage.c: Add handle_ss_stream()
3. Test: CLIENT> STREAM filename
```

**Files to edit**:
- `src/client.c` - Add `execute_stream()` 
- `src/storage.c` - Add `handle_ss_stream()`
- `src/client.c` parse_and_execute_command() - Add `STREAM` case

**Test**:
```
Client: STREAM test.txt
--- Streaming test.txt ---
hello world this is a test
--- End of Stream ---
(with 0.1s delays between words)
```

---

## DO THIS NEXT (3-4 Hours) - 60 Marks

### Task 2.1: ADDACCESS/REMACCESS (15 marks, 2 hours)

**Files to edit**:
- `src/client.c` - Add `execute_addaccess()` and `execute_remaccess()`
- `src/nameserver.c` - Add `handle_addaccess()` and `handle_remaccess()`
- `src/client.c` parse_and_execute_command() - Add `ADDACCESS` and `REMACCESS` cases

**Test**:
```
Client (alice): ADDACCESS -R myfile.txt bob
-> Access granted successfully!
Client (alice): INFO myfile.txt
-> Access: alice (RW), bob (R)
Client (alice): REMACCESS myfile.txt bob
-> Access removed successfully!
```

### Task 2.2: EXEC (15 marks, 2 hours)

**Files to edit**:
- `src/client.c` - Add `execute_exec()`
- `src/nameserver.c` - Add `handle_exec()`
- `src/client.c` parse_and_execute_command() - Add `EXEC` case

**Test**:
```
Create file with: echo "hello"; ls
Client: EXEC commands.txt
hello
commands.txt
file.txt
...
```

### Task 2.3: Fix WRITE Operation (Sentence Parsing) (15 marks, 2-3 hours)

**CRITICAL ISSUE**: Sentences not parsed correctly. This breaks WRITE operations.

**Files to edit**:
- `src/storage.c` - Implement:
  - `load_file_and_parse_sentences()` - Split on `.!?`
  - `save_sentences_to_file()` - Join sentences
  - `count_words_in_sentence()` - Word counting
  - Fix `build_sentence_from_operations()` - Multi-word inserts

**Test**:
```
1. CREATE test.txt
2. WRITE test.txt 0
   > 1 Hello world.
   ETIRW
3. READ test.txt
   -> Hello world.
4. WRITE test.txt 1 (NEW sentence)
   > 1 How are you.
   ETIRW
5. READ test.txt
   -> Hello world. How are you.
```

### Task 2.4: UNDO Backup Mechanism (10 marks, 1.5 hours)

**Files to edit**:
- `src/storage.c` - Implement:
  - `create_backup()` - Create `.undo` file
  - `restore_from_backup()` - Restore from `.undo`
  - Modify `handle_ss_write_lock()` to call `create_backup()`

**Test**:
```
1. READ file.txt -> "original content"
2. WRITE file.txt 0
   > 1 new content
   ETIRW
3. READ file.txt -> "new content"
4. UNDO file.txt
5. READ file.txt -> "original content"
```

---

## ⚠️ IF SHORT ON TIME (Prioritize This Order)

1. **LIST** (1 hr, 10 marks) ✅
2. **STREAM** (2 hrs, 15 marks) ✅
3. **ADDACCESS/REMACCESS** (2 hrs, 15 marks) ✅
4. **EXEC** (2 hrs, 15 marks) ✅
5. **Fix WRITE** (2 hrs, 15 marks) ✅
6. **UNDO** (2 hrs, 10 marks) ✅

**Total with these**: **80 marks in ~11 hours**

---

## 🔧 Quick Fixes to Apply Now

### Fix 1: Compilation Warning

**File**: `src/storage.c` line 47

```c
// OLD:
typedef struct {
    int word_index;
    char text[1024];
} WordOp;

// Moved BEFORE function definition
```

Change: Move `typedef struct WordOp` definition to top of file before `build_sentence_from_operations()` is called.

### Fix 2: Add Missing Headers

Check all files have proper includes for `popen()`, `isspace()`, etc.

```c
// Add to src/storage.c if missing:
#include <ctype.h>
```

---

## 🧪 Testing Strategy (Parallel with Implementation)

While implementing features, test each one:

```bash
# Terminal 1: NameServer
./nameserver 9999

# Terminal 2: Storage Server
./storage ss1 127.0.0.1 9999 8000 ./ss1_storage

# Terminal 3: Client 1
./client 127.0.0.1 9999

# (Optional) Terminal 4: Client 2
./client 127.0.0.1 9999
```

**Test sequence**:
```
Client 1: CREATE testfile.txt
Client 1: WRITE testfile.txt 0
-> 1 First sentence.
-> ETIRW
Client 1: READ testfile.txt
Client 1: LIST
Client 1: ADDACCESS -R testfile.txt user2
Client 1: INFO testfile.txt
Client 2: READ testfile.txt
Client 2: STREAM testfile.txt
Client 1: DELETE testfile.txt
```

---

## 📊 Expected Final Score

With all implementations above: **~200/250 marks**

Breakdown:
- User Functionalities: 140/150 (missing only advanced flag combos)
- System Requirements: 35/40 (good coverage)
- Specifications: 10/10 (basic met)
- Bonus: 0/50 (skipped)

---

## 🎯 GitHub Commit Checklist

After each feature, commit:

```bash
# After LIST
git add -A
git commit -m "feat: implement LIST USERS command"

# After STREAM
git commit -m "feat: implement STREAM with 0.1s word delays"

# After ADDACCESS/REMACCESS
git commit -m "feat: implement access control ADDACCESS/REMACCESS"

# After EXEC
git commit -m "feat: implement EXEC shell command execution"

# After fixes
git commit -m "fix: sentence parsing with . ! ? delimiters"

# After UNDO
git commit -m "feat: implement UNDO backup mechanism"
```

---

## 💪 Motivation

You're at ~85/250 marks already. With these 6 implementations:
- **+15 marks** for each of: LIST, STREAM, EXEC, ADDACCESS/REMACCESS, WRITE fix, UNDO
- **Total: +80 marks → 165/250 total**

That's getting you from **34% → 66% score** with focused work!

The infrastructure is solid. You just need to fill in the handler functions and test. You've got this! 🚀

---

## ⏰ Timeline Estimate

| Time | Task | Status |
|------|------|--------|
| Now | Commit & ready code | START |
| +1 hr | LIST implemented & tested | ✅ 10 marks |
| +3 hrs | STREAM implemented & tested | ✅ 15 marks |
| +5 hrs | ADDACCESS/REMACCESS impl & tested | ✅ 15 marks |
| +7 hrs | EXEC implemented & tested | ✅ 15 marks |
| +9 hrs | WRITE fix & tested | ✅ 15 marks |
| +11 hrs | UNDO backup & tested | ✅ 10 marks |
| +12 hrs | Final testing & submission | ✅ DONE |

**If you start NOW and work focused, you can complete all of these by 11 PM!** 💪

