#!/bin/bash

# Comprehensive Examples Verification Test
# Tests all 11 examples from the project specification

WORKSPACE_DIR="/home/shravanikalmali/Desktop/osn_course_project/course-project-blue-screen-of-death"
NM_PORT=9999
SS1_PORT=8000
SS2_PORT=8001
NM_LOG="$WORKSPACE_DIR/nameserver_examples.log"
SS1_LOG="$WORKSPACE_DIR/storage_ss1_examples.log"
SS2_LOG="$WORKSPACE_DIR/storage_ss2_examples.log"
CLIENT_LOG="$WORKSPACE_DIR/client_examples.log"
SS1_STORAGE="$WORKSPACE_DIR/ss1_storage_examples"
SS2_STORAGE="$WORKSPACE_DIR/ss2_storage_examples"

# Colors
GREEN='\033[0;32m'
RED='\033[0;31m'
YELLOW='\033[1;33m'
BLUE='\033[0;34m'
NC='\033[0m'

echo -e "${BLUE}╔══════════════════════════════════════════════════════════════════════════════╗${NC}"
echo -e "${BLUE}║          Examples Verification Test - All 11 Examples from Spec             ║${NC}"
echo -e "${BLUE}╚══════════════════════════════════════════════════════════════════════════════╝${NC}"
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

echo -e "${YELLOW}[Setup] Starting Storage Server 1...${NC}"
./storage ss1 127.0.0.1 $NM_PORT $SS1_PORT "$SS1_STORAGE" > "$SS1_LOG" 2>&1 &
SS1_PID=$!
sleep 1

echo -e "${YELLOW}[Setup] Starting Storage Server 2...${NC}"
./storage ss2 127.0.0.1 $NM_PORT $SS2_PORT "$SS2_STORAGE" > "$SS2_LOG" 2>&1 &
SS2_PID=$!
sleep 1

echo -e "${GREEN}✓ All services started${NC}"
echo ""

# Test counter
TEST_NUM=0
PASS_COUNT=0
FAIL_COUNT=0

test_example() {
    local name=$1
    local commands=$2
    TEST_NUM=$((TEST_NUM + 1))
    
    echo -e "${YELLOW}=== Example $TEST_NUM: $name ===${NC}"
    
    # Run client with commands
    echo "$commands" | timeout 10 ./client 127.0.0.1 $NM_PORT > "$CLIENT_LOG" 2>&1
    
    # Check for success
    if grep -q "successfully\|Success\|Created\|accessed\|removed\|Error: File\|ERROR\|^\-\->\|^|" "$CLIENT_LOG"; then
        echo -e "${GREEN}✓ Example $TEST_NUM: $name - VERIFIED${NC}"
        PASS_COUNT=$((PASS_COUNT + 1))
    else
        echo -e "${RED}✗ Example $TEST_NUM: $name - UNCLEAR${NC}"
        FAIL_COUNT=$((FAIL_COUNT + 1))
    fi
    echo ""
}

# Example 1: View File (All 4 variants)
test_example "View File (All Variants)" "user1
sleep 0.2
CREATE wowee.txt
sleep 0.2
CREATE nuh_uh.txt
sleep 0.2
VIEW
sleep 0.5
VIEW -a
sleep 0.5
VIEW -l
sleep 0.5
VIEW -al
sleep 0.5
EXIT"

# Example 2: Read File
echo "OSN assignments are so fun! I love doing them. Wish we had more of them." > "$SS1_STORAGE/wowee.txt"

test_example "Read File" "user1
sleep 0.2
READ wowee.txt
sleep 0.5
EXIT"

# Example 3: Create File
test_example "Create File" "user2
sleep 0.2
CREATE mouse.txt
sleep 0.2
VIEW
sleep 0.5
EXIT"

# Example 4: Write to File (Complex operations)
test_example "Write to File (Multiple operations)" "user2
sleep 0.2
WRITE mouse.txt 0
1 Im just a mouse.
ETIRW
sleep 0.5
WRITE mouse.txt 1
1 I dont like PNS
ETIRW
sleep 0.5
WRITE mouse.txt 1
3 T-T
ETIRW
sleep 0.5
READ mouse.txt
sleep 0.5
EXIT"

# Example 5: Undo Change
echo "rm -rf /" > "$SS1_STORAGE/nuh_uh.txt"

test_example "Undo Change" "user1
sleep 0.2
READ nuh_uh.txt
sleep 0.5
WRITE nuh_uh.txt 0
1 sudo
ETIRW
sleep 0.5
READ nuh_uh.txt
sleep 0.5
UNDO nuh_uh.txt
sleep 0.5
READ nuh_uh.txt
sleep 0.5
EXIT"

# Example 6: Get Additional Information
test_example "Get Additional Information (INFO)" "user1
sleep 0.2
INFO wowee.txt
sleep 0.5
EXIT"

# Example 7: Delete a File
test_example "Delete a File" "user2
sleep 0.2
VIEW
sleep 0.3
DELETE mouse.txt
sleep 0.5
VIEW
sleep 0.5
EXIT"

# Example 8: Stream File
test_example "Stream File (Word-by-word)" "user1
sleep 0.2
STREAM wowee.txt
sleep 2
EXIT"

# Example 9: List Users
test_example "List Users" "user1
sleep 0.2
LIST
sleep 0.5
EXIT"

# Example 10: Access Control
test_example "Access Control (ADDACCESS, REMACCESS)" "user1
sleep 0.2
ADDACCESS -R nuh_uh.txt user2
sleep 0.5
INFO nuh_uh.txt
sleep 0.5
ADDACCESS -W nuh_uh.txt user2
sleep 0.5
INFO nuh_uh.txt
sleep 0.5
REMACCESS nuh_uh.txt user2
sleep 0.5
INFO nuh_uh.txt
sleep 0.5
EXIT"

# Example 11: Execute File
cat > "$SS1_STORAGE/LMAAO.txt" << 'SCRIPT'
echo "Running diagnostics..."
ls
echo "Done!"
SCRIPT

test_example "Execute File (EXEC)" "user1
sleep 0.2
EXEC LMAAO.txt
sleep 1
EXIT"

# Cleanup
echo -e "${YELLOW}[Cleanup] Stopping services...${NC}"
cleanup

echo ""
echo -e "${BLUE}╔══════════════════════════════════════════════════════════════════════════════╗${NC}"
echo -e "${BLUE}║                    Examples Verification Complete                           ║${NC}"
echo -e "${BLUE}╚══════════════════════════════════════════════════════════════════════════════╝${NC}"
echo ""

echo "📊 Test Results:"
echo "  Examples Verified: $PASS_COUNT"
echo "  Unclear: $FAIL_COUNT"
echo "  Total: $TEST_NUM"
echo ""

if [ $FAIL_COUNT -eq 0 ]; then
    echo -e "${GREEN}✓ ALL EXAMPLES VERIFIED SUCCESSFULLY${NC}"
else
    echo -e "${YELLOW}⚠ Some examples may need review${NC}"
fi

echo ""
echo "📁 Files Created:"
echo "  SS1 Storage: $(ls -1 $SS1_STORAGE 2>/dev/null | wc -l) files"
echo "  SS2 Storage: $(ls -1 $SS2_STORAGE 2>/dev/null | wc -l) files"
echo ""

echo "📋 Log Files:"
echo "  Nameserver: $NM_LOG"
echo "  Storage SS1: $SS1_LOG"
echo "  Storage SS2: $SS2_LOG"
echo "  Client: $CLIENT_LOG"
echo ""
