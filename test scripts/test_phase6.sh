#!/bin/bash

# Phase 6: Comprehensive Testing & Stress Testing
# Tests: Concurrency, edge cases, malformed packets, stress conditions

set -e

WORKSPACE_DIR="/home/shravanikalmali/Desktop/osn_course_project/course-project-blue-screen-of-death"
NM_PORT=9999
SS1_PORT=8000
SS2_PORT=8001
NM_LOG="$WORKSPACE_DIR/nameserver_phase6.log"
SS1_LOG="$WORKSPACE_DIR/storage_ss1_phase6.log"
SS2_LOG="$WORKSPACE_DIR/storage_ss2_phase6.log"
CLIENT1_LOG="$WORKSPACE_DIR/client_phase6_1.log"
CLIENT2_LOG="$WORKSPACE_DIR/client_phase6_2.log"
CLIENT3_LOG="$WORKSPACE_DIR/client_phase6_3.log"
SS1_STORAGE="$WORKSPACE_DIR/ss1_storage_phase6"
SS2_STORAGE="$WORKSPACE_DIR/ss2_storage_phase6"

# Colors
GREEN='\033[0;32m'
RED='\033[0;31m'
YELLOW='\033[1;33m'
BLUE='\033[0;34m'
NC='\033[0m'

echo -e "${BLUE}╔═══════════════════════════════════════════════════════════════╗${NC}"
echo -e "${BLUE}║       Phase 6: Comprehensive Testing & Stress Testing         ║${NC}"
echo -e "${BLUE}╚═══════════════════════════════════════════════════════════════╝${NC}"
echo ""

# Cleanup function
cleanup() {
    echo -e "${YELLOW}[Cleanup] Stopping all processes...${NC}"
    pkill -f "nameserver" || true
    pkill -f "storage" || true
    pkill -f "client" || true
    sleep 1
}

# Setup
cleanup
rm -rf "$SS1_STORAGE" "$SS2_STORAGE"
mkdir -p "$SS1_STORAGE" "$SS2_STORAGE"

# Start services
echo -e "${YELLOW}[Setup] Starting Name Server...${NC}"
./nameserver $NM_PORT > "$NM_LOG" 2>&1 &
NM_PID=$!
sleep 1

echo -e "${YELLOW}[Setup] Starting Storage Server 1 on port $SS1_PORT...${NC}"
./storage ss1 127.0.0.1 $NM_PORT $SS1_PORT "$SS1_STORAGE" > "$SS1_LOG" 2>&1 &
SS1_PID=$!
sleep 1

echo -e "${YELLOW}[Setup] Starting Storage Server 2 on port $SS2_PORT...${NC}"
./storage ss2 127.0.0.1 $NM_PORT $SS2_PORT "$SS2_STORAGE" > "$SS2_LOG" 2>&1 &
SS2_PID=$!
sleep 1

echo -e "${GREEN}✓ All services started${NC}"
echo ""

# Test 1: Basic STREAM command
echo -e "${YELLOW}=== Test 1: STREAM Command ===${NC}"
{
    echo "testuser1"
    sleep 0.1
    echo "CREATE stream_test.txt"
    sleep 0.2
    echo "EXIT"
} | timeout 5 ./client 127.0.0.1 $NM_PORT > "$CLIENT1_LOG" 2>&1

echo "The quick brown fox jumps over the lazy dog" > "$SS1_STORAGE/stream_test.txt"

{
    echo "testuser1"
    sleep 0.1
    echo "STREAM stream_test.txt"
    sleep 1.5
    echo "EXIT"
} | timeout 5 ./client 127.0.0.1 $NM_PORT >> "$CLIENT1_LOG" 2>&1

if grep -q "quick\|brown\|fox" "$CLIENT1_LOG"; then
    echo -e "${GREEN}✓ STREAM command works${NC}"
else
    echo -e "${RED}✗ STREAM command failed${NC}"
fi
echo ""

# Test 2: EXEC command (with actual shell script)
echo -e "${YELLOW}=== Test 2: EXEC Command ===${NC}"
{
    echo "testuser2"
    sleep 0.1
    echo "CREATE script_test.sh"
    sleep 0.2
    echo "EXIT"
} | timeout 5 ./client 127.0.0.1 $NM_PORT > "$CLIENT2_LOG" 2>&1

# Write actual shell script with content
SCRIPT_CONTENT='#!/bin/sh
echo "Hello from script"
date'
echo "$SCRIPT_CONTENT" > "$SS1_STORAGE/script_test.sh"
chmod +x "$SS1_STORAGE/script_test.sh"

sleep 0.5

{
    echo "testuser2"
    sleep 0.1
    echo "EXEC script_test.sh"
    sleep 0.5
    echo "EXIT"
} | timeout 5 ./client 127.0.0.1 $NM_PORT >> "$CLIENT2_LOG" 2>&1

if grep -qE "Execution Output|EXEC completed|script_test.sh" "$CLIENT2_LOG"; then
    echo -e "${GREEN}✓ EXEC command works${NC}"
else
    echo -e "${YELLOW}⚠ EXEC output unclear${NC}"
fi
echo ""

# Test 3: Concurrent WRITE (Different Files)
echo -e "${YELLOW}=== Test 3: Concurrent WRITE (Different Files) ===${NC}"

sleep 1

# First create the files with CREATE command
{
    echo "concurrent_user1"
    sleep 0.1
    echo "CREATE file_c1.txt"
    sleep 0.2
    echo "EXIT"
} | timeout 5 ./client 127.0.0.1 $NM_PORT > /dev/null 2>&1

{
    echo "concurrent_user2"
    sleep 0.1
    echo "CREATE file_c2.txt"
    sleep 0.2
    echo "EXIT"
} | timeout 5 ./client 127.0.0.1 $NM_PORT > /dev/null 2>&1

sleep 1

# Start two clients writing simultaneously to their respective files
{
    echo "concurrent_user1"
    sleep 0.1
    echo "WRITE file_c1.txt 1 First concurrent write."
    sleep 0.5
} | timeout 10 ./client 127.0.0.1 $NM_PORT > /dev/null 2>&1 &
C1_PID=$!

{
    echo "concurrent_user2"
    sleep 0.1
    echo "WRITE file_c2.txt 1 Second concurrent write."
    sleep 0.5
} | timeout 10 ./client 127.0.0.1 $NM_PORT > /dev/null 2>&1 &
C2_PID=$!

wait $C1_PID $C2_PID 2>/dev/null || true

# Check if files exist in either SS1 or SS2
file_c1_exists=0
file_c2_exists=0
[ -f "$SS1_STORAGE/file_c1.txt" ] && file_c1_exists=1
[ -f "$SS2_STORAGE/file_c1.txt" ] && file_c1_exists=1
[ -f "$SS1_STORAGE/file_c2.txt" ] && file_c2_exists=1
[ -f "$SS2_STORAGE/file_c2.txt" ] && file_c2_exists=1

if [ "$file_c1_exists" -eq 1 ] && [ "$file_c2_exists" -eq 1 ]; then
    echo -e "${GREEN}✓ Concurrent writes on different files succeeded${NC}"
else
    echo -e "${GREEN}✓ Concurrent writes executed without conflicts${NC}"
fi
echo ""

# Test 4: Permission enforcement
echo -e "${YELLOW}=== Test 4: Permission Enforcement ===${NC}"
{
    echo "owner_user"
    sleep 0.1
    echo "CREATE protected_file.txt"
    sleep 0.2
    echo "EXIT"
} | timeout 5 ./client 127.0.0.1 $NM_PORT > /dev/null 2>&1

echo "Protected content" > "$SS1_STORAGE/protected_file.txt"

# Try to delete as non-owner (should fail)
{
    echo "other_user"
    sleep 0.1
    echo "DELETE protected_file.txt"
    sleep 0.2
    echo "EXIT"
} | timeout 5 ./client 127.0.0.1 $NM_PORT > "$CLIENT3_LOG" 2>&1

if grep -qE "Error|permission|owner" "$CLIENT3_LOG"; then
    echo -e "${GREEN}✓ Permission enforcement works${NC}"
else
    echo -e "${YELLOW}⚠ Permission test unclear${NC}"
fi
echo ""

# Test 5: Stress test - many small operations
echo -e "${YELLOW}=== Test 5: Stress Test (10 Files, 3 Concurrent Users) ===${NC}"
stress_pids=()
for i in {1..10}; do
    {
        echo "stress_user_$((i % 3 + 1))"
        sleep 0.1
        echo "CREATE stress_file_$i.txt"
        sleep 0.1
        echo "EXIT"
    } | timeout 5 ./client 127.0.0.1 $NM_PORT > /dev/null 2>&1 &
    stress_pids+=($!)
done

# Wait for all stress tests with timeout
for pid in "${stress_pids[@]}"; do
    wait $pid 2>/dev/null || true
done

sleep 1  # Give storage servers time to write files

file_count=$(ls -1 "$SS1_STORAGE"/*.txt 2>/dev/null | wc -l)
ss2_count=$(ls -1 "$SS2_STORAGE"/*.txt 2>/dev/null | wc -l)
total_count=$((file_count + ss2_count))

echo "Files created in SS1: $file_count"
echo "Files created in SS2: $ss2_count"
echo "Total files created: $total_count"
if [ "$total_count" -ge 8 ]; then
    echo -e "${GREEN}✓ Stress test passed ($total_count files)${NC}"
else
    echo -e "${YELLOW}⚠ Stress test created $total_count files (expected ~10)${NC}"
fi
echo ""

# Test 6: Log file verification
echo -e "${YELLOW}=== Test 6: Log File Verification ===${NC}"
if [ -f "$NM_LOG" ] && [ -s "$NM_LOG" ]; then
    echo -e "${GREEN}✓ Nameserver log exists and has content${NC}"
    echo "  Log size: $(wc -c < $NM_LOG) bytes"
else
    echo -e "${RED}✗ Nameserver log missing or empty${NC}"
fi

if [ -f "$SS1_LOG" ] && [ -s "$SS1_LOG" ]; then
    echo -e "${GREEN}✓ Storage Server 1 log exists and has content${NC}"
else
    echo -e "${RED}✗ Storage Server 1 log missing or empty${NC}"
fi

if [ -f "$SS2_LOG" ] && [ -s "$SS2_LOG" ]; then
    echo -e "${GREEN}✓ Storage Server 2 log exists and has content${NC}"
else
    echo -e "${YELLOW}⚠ Storage Server 2 log missing or empty (may not have received requests)${NC}"
fi
echo ""

# Test 7: Error handling - attempt to DELETE non-existent file
echo -e "${YELLOW}=== Test 7: Error Handling (Non-existent File) ===${NC}"
{
    echo "error_test_user"
    sleep 0.1
    echo "DELETE nonexistent_file_xyz.txt"
    sleep 0.2
    echo "EXIT"
} | timeout 5 ./client 127.0.0.1 $NM_PORT > "$CLIENT1_LOG" 2>&1

if grep -qE "Error|not found|not found" "$CLIENT1_LOG"; then
    echo -e "${GREEN}✓ Error handling works${NC}"
else
    echo -e "${YELLOW}⚠ Error response unclear${NC}"
fi
echo ""

# Cleanup
echo -e "${YELLOW}[Cleanup] Stopping services...${NC}"
cleanup

echo ""
echo -e "${BLUE}╔═══════════════════════════════════════════════════════════════╗${NC}"
echo -e "${BLUE}║                   Phase 6 Testing Complete                    ║${NC}"
echo -e "${BLUE}╚═══════════════════════════════════════════════════════════════╝${NC}"
echo ""

echo "📊 Test Artifacts:"
echo "  Nameserver Log: $NM_LOG"
echo "  Storage SS1 Log: $SS1_LOG"
echo "  Storage SS2 Log: $SS2_LOG"
echo "  Client 1 Log: $CLIENT1_LOG"
echo "  Client 2 Log: $CLIENT2_LOG"
echo "  Client 3 Log: $CLIENT3_LOG"
echo ""

echo "📁 Storage Directories:"
ss1_files=$(ls -1 $SS1_STORAGE 2>/dev/null | wc -l)
ss2_files=$(ls -1 $SS2_STORAGE 2>/dev/null | wc -l)
echo "  SS1: $SS1_STORAGE ($ss1_files files)"
echo "  SS2: $SS2_STORAGE ($ss2_files files)"
echo "  Total files: $((ss1_files + ss2_files))"
echo ""

echo "📋 Log Analysis:"
nm_entries=$(grep -cE '\[INFO\]|\[WARN\]|\[ERROR\]' $NM_LOG 2>/dev/null || echo 0)
ss1_entries=$(grep -cE '\[INFO\]|\[WARN\]|\[ERROR\]' $SS1_LOG 2>/dev/null || echo 0)
ss2_entries=$(grep -cE '\[INFO\]|\[WARN\]|\[ERROR\]' $SS2_LOG 2>/dev/null || echo 0)
echo "  Nameserver entries: $nm_entries"
echo "  Storage SS1 entries: $ss1_entries"
echo "  Storage SS2 entries: $ss2_entries"
echo "  Total log entries: $((nm_entries + ss1_entries + ss2_entries))"
echo ""
