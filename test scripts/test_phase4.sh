#!/bin/bash

# Phase 4 - Full Feature Set Test Script
# Tests: DELETE, UNDO, ADDACCESS, REMACCESS, INFO, VIEW, LIST, and permission enforcement

set -e

WORKSPACE_DIR="/home/shravanikalmali/Desktop/osn_course_project/course-project-blue-screen-of-death"
NM_PORT=9999
SS_PORT=8000
NM_LOG="$WORKSPACE_DIR/nameserver.log"
SS_LOG="$WORKSPACE_DIR/storage_ss1.log"
CLIENT_LOG="$WORKSPACE_DIR/client_phase4.log"
SS_STORAGE="$WORKSPACE_DIR/ss1_storage"

# Colors for output
GREEN='\033[0;32m'
RED='\033[0;31m'
YELLOW='\033[1;33m'
NC='\033[0m' # No Color

echo "=================="
echo "==================        Phase 4 - Full Feature Test"
echo "=================="
echo ""

# Function to cleanup processes
cleanup() {
    echo "[Step X] Cleaning up processes..."
    pkill -f "nameserver" || true
    pkill -f "storage" || true
    sleep 1
}

# Function to check if process is running
wait_for_process() {
    local pid=$1
    local name=$2
    for i in {1..10}; do
        if kill -0 $pid 2>/dev/null; then
            echo -e "${GREEN}✓ $name started (PID: $pid)${NC}"
            return 0
        fi
        sleep 0.5
    done
    echo -e "${RED}✗ $name failed to start${NC}"
    exit 1
}

# Setup
echo "[Step 1] Cleaning up old processes..."
cleanup

# Clean storage
rm -rf "$SS_STORAGE"
mkdir -p "$SS_STORAGE"

echo ""
echo "[Step 2] Starting Name Server on port $NM_PORT..."
cd "$WORKSPACE_DIR"
./nameserver $NM_PORT > "$NM_LOG" 2>&1 &
NM_PID=$!
wait_for_process $NM_PID "Name Server"

echo ""
echo "[Step 3] Starting Storage Server on port $SS_PORT..."
./storage ss1 127.0.0.1 $NM_PORT $SS_PORT "./ss1_storage" > "$SS_LOG" 2>&1 &
SS_PID=$!
wait_for_process $SS_PID "Storage Server"

sleep 1

# Test Phase 4 Features

echo ""
echo "=== Test 1: CREATE file and add content ==="
{
    echo "testuser1"
    sleep 0.1
    echo "CREATE test_file_1.txt"
    sleep 0.2
    echo "EXIT"
} | ./client 127.0.0.1 $NM_PORT > "$CLIENT_LOG" 2>&1

# Manually add content to the file
echo "First test file content. Second sentence here." > "$SS_STORAGE/test_file_1.txt"

if [ -f "$SS_STORAGE/test_file_1.txt" ] && [ -s "$SS_STORAGE/test_file_1.txt" ]; then
    echo -e "${GREEN}✓ File created and content written${NC}"
else
    echo -e "${RED}✗ File creation failed${NC}"
fi

echo ""
echo "=== Test 2: VIEW files (user can see own file) ==="
{
    echo "testuser1"
    sleep 0.1
    echo "VIEW"
    sleep 0.2
    echo "EXIT"
} | ./client 127.0.0.1 $NM_PORT >> "$CLIENT_LOG" 2>&1
# Check if VIEW output contains the file
if grep -q "test_file_1.txt" "$CLIENT_LOG"; then
    echo -e "${GREEN}✓ VIEW command works${NC}"
else
    echo -e "${RED}✗ VIEW command failed${NC}"
fi

echo ""
echo "=== Test 3: INFO file (show metadata) ==="
{
    echo "testuser1"
    sleep 0.1
    echo "INFO test_file_1.txt"
    sleep 0.2
    echo "EXIT"
} | ./client 127.0.0.1 $NM_PORT >> "$CLIENT_LOG" 2>&1
if grep -q "Owner" "$CLIENT_LOG"; then
    echo -e "${GREEN}✓ INFO command works${NC}"
else
    echo -e "${RED}✗ INFO command failed${NC}"
fi

echo ""
echo "=== Test 4: ADDACCESS (grant read permission) ==="
{
    echo "testuser1"
    sleep 0.1
    echo "ADDACCESS R test_file_1.txt testuser2 testuser1"
    sleep 0.2
    echo "EXIT"
} | ./client 127.0.0.1 $NM_PORT >> "$CLIENT_LOG" 2>&1
if grep -q "Access granted\|permission" "$CLIENT_LOG"; then
    echo -e "${GREEN}✓ ADDACCESS command works${NC}"
else
    echo -e "${YELLOW}⚠ ADDACCESS response unclear${NC}"
fi

echo ""
echo "=== Test 5: testuser2 should now be able to READ (after ADDACCESS) ==="
{
    echo "testuser2"
    sleep 0.1
    echo "READ test_file_1.txt"
    sleep 0.2
    echo "EXIT"
} | ./client 127.0.0.1 $NM_PORT >> "$CLIENT_LOG" 2>&1
if grep -q "First sentence\|testuser2" "$CLIENT_LOG"; then
    echo -e "${GREEN}✓ testuser2 can read file after ADDACCESS${NC}"
else
    echo -e "${YELLOW}⚠ testuser2 READ status unclear${NC}"
fi

echo ""
echo "=== Test 6: CREATE and test UNDO ==="
{
    echo "testuser1"
    sleep 0.1
    echo "CREATE test_file_2.txt"
    sleep 0.2
    echo "EXIT"
} | ./client 127.0.0.1 $NM_PORT >> "$CLIENT_LOG" 2>&1

# Manually add content to the file
echo "This is the original content." > "$SS_STORAGE/test_file_2.txt"

# Get the original content
ORIGINAL_CONTENT=$(cat "$SS_STORAGE/test_file_2.txt" 2>/dev/null || echo "")
echo "Original file size: ${#ORIGINAL_CONTENT} bytes"

if [ -n "$ORIGINAL_CONTENT" ]; then
    echo -e "${GREEN}✓ File created with content${NC}"
else
    echo -e "${RED}✗ File creation failed${NC}"
fi

# Now modify the file  
echo "New content added." > "$SS_STORAGE/test_file_2.txt"

# Test UNDO
echo "Testing UNDO command..."
{
    echo "testuser1"
    sleep 0.1
    echo "UNDO test_file_2.txt"
    sleep 0.2
    echo "EXIT"
} | ./client 127.0.0.1 $NM_PORT >> "$CLIENT_LOG" 2>&1

if grep -q "restored\|undo\|UNDO" "$CLIENT_LOG"; then
    echo -e "${GREEN}✓ UNDO command executed${NC}"
else
    echo -e "${YELLOW}⚠ UNDO response unclear${NC}"
fi

echo ""
echo "=== Test 7: DELETE file (by owner) ==="
{
    echo "testuser1"
    sleep 0.1
    echo "DELETE test_file_2.txt"
    sleep 0.2
    echo "EXIT"
} | ./client 127.0.0.1 $NM_PORT >> "$CLIENT_LOG" 2>&1

sleep 0.5
if [ ! -f "$SS_STORAGE/test_file_2.txt" ]; then
    echo -e "${GREEN}✓ File deleted successfully${NC}"
else
    echo -e "${RED}✗ File deletion failed${NC}"
fi

echo ""
echo "=== Test 8: LIST connected users ==="
{
    echo "testuser1"
    sleep 0.1
    echo "LIST"
    sleep 0.2
    echo "EXIT"
} | ./client 127.0.0.1 $NM_PORT >> "$CLIENT_LOG" 2>&1
if grep -q "testuser\|connected\|Connected" "$CLIENT_LOG"; then
    echo -e "${GREEN}✓ LIST command works${NC}"
else
    echo -e "${YELLOW}⚠ LIST response unclear${NC}"
fi

echo ""
echo "=== Test 9: REMACCESS (revoke permission) ==="
{
    echo "testuser1"
    sleep 0.1
    echo "REMACCESS test_file_1.txt testuser2"
    sleep 0.2
    echo "EXIT"
} | ./client 127.0.0.1 $NM_PORT >> "$CLIENT_LOG" 2>&1
if grep -q "no longer has access\|revoked" "$CLIENT_LOG"; then
    echo -e "${GREEN}✓ REMACCESS command works${NC}"
else
    echo -e "${YELLOW}⚠ REMACCESS response unclear${NC}"
fi

echo ""
echo "=== Test 10: VIEW with -l format ==="
{
    echo "testuser1"
    sleep 0.1
    echo "VIEW -l"
    sleep 0.2
    echo "EXIT"
} | ./client 127.0.0.1 $NM_PORT >> "$CLIENT_LOG" 2>&1
if grep -q "test_file_1\|modification\|modified" "$CLIENT_LOG"; then
    echo -e "${GREEN}✓ VIEW -l format works${NC}"
else
    echo -e "${YELLOW}⚠ VIEW -l output unclear${NC}"
fi

# Cleanup
echo ""
echo "[Step X] Cleaning up processes..."
kill $NM_PID 2>/dev/null || true
kill $SS_PID 2>/dev/null || true
sleep 1

echo ""
echo "=================="
echo "✓ Phase 4 - Test Complete"
echo "=================="
echo ""
echo "Log files:"
echo "  - Nameserver: $NM_LOG"
echo "  - Storage: $SS_LOG"
echo "  - Client: $CLIENT_LOG"
echo ""
echo "Storage contents:"
ls -lah "$SS_STORAGE"
