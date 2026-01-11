#!/bin/bash

# Color codes for output
RED='\033[0;31m'
GREEN='\033[0;32m'
YELLOW='\033[1;33m'
NC='\033[0m' # No Color

# Test configuration
NM_PORT=9999
SS_PORT=8000
TIMEOUT=5
TEST_FILENAME="test_milestone2.txt"
TEST_CONTENT="Hello from Milestone 2! This is a test file."

echo -e "${YELLOW}========================================${NC}"
echo -e "${YELLOW}Phase 2 - Milestone 2 Test${NC}"
echo -e "${YELLOW}CREATE and READ Operations${NC}"
echo -e "${YELLOW}========================================${NC}"

# Clean up old processes
echo -e "${YELLOW}[Step 1] Cleaning up old processes...${NC}"
pkill -f "nameserver" 2>/dev/null
pkill -f "storage" 2>/dev/null
pkill -f "client" 2>/dev/null
sleep 1

# Clean up storage directory
rm -rf ./ss1_storage
mkdir -p ./ss1_storage

# Start Name Server
echo -e "${YELLOW}[Step 2] Starting Name Server on port ${NM_PORT}...${NC}"
./nameserver $NM_PORT > /tmp/nm.log 2>&1 &
NM_PID=$!
sleep 2

if ! ps -p $NM_PID > /dev/null; then
    echo -e "${RED}✗ Name Server failed to start${NC}"
    exit 1
fi
echo -e "${GREEN}✓ Name Server started (PID: $NM_PID)${NC}"

# Start Storage Server
echo -e "${YELLOW}[Step 3] Starting Storage Server on port ${SS_PORT}...${NC}"
./storage ss1 127.0.0.1 $NM_PORT $SS_PORT ./ss1_storage > /tmp/ss.log 2>&1 &
SS_PID=$!
sleep 2

if ! ps -p $SS_PID > /dev/null; then
    echo -e "${RED}✗ Storage Server failed to start${NC}"
    kill $NM_PID 2>/dev/null
    exit 1
fi
echo -e "${GREEN}✓ Storage Server started (PID: $SS_PID)${NC}"

# Test 1: CREATE file via client
echo -e "${YELLOW}[Test 1] CREATE file via client...${NC}"
echo -e "testuser\nCREATE $TEST_FILENAME\nEXIT" | timeout $TIMEOUT ./client 127.0.0.1 $NM_PORT > /tmp/client_create.log 2>&1

# Check if file was created on storage server
if [ -f "./ss1_storage/$TEST_FILENAME" ]; then
    echo -e "${GREEN}✓ File created successfully on storage server${NC}"
else
    echo -e "${RED}✗ File was not created on storage server${NC}"
    kill $NM_PID $SS_PID 2>/dev/null
    exit 1
fi

# Test 2: Manually add content to the file
echo -e "${YELLOW}[Test 2] Manually adding content to file...${NC}"
echo "$TEST_CONTENT" > "./ss1_storage/$TEST_FILENAME"
if grep -q "Hello from Milestone 2" "./ss1_storage/$TEST_FILENAME"; then
    echo -e "${GREEN}✓ Content added to file${NC}"
else
    echo -e "${RED}✗ Failed to add content to file${NC}"
    kill $NM_PID $SS_PID 2>/dev/null
    exit 1
fi

# Test 3: READ file via client
echo -e "${YELLOW}[Test 3] READ file via client...${NC}"
echo -e "testuser2\nREAD $TEST_FILENAME\nEXIT" | timeout $TIMEOUT ./client 127.0.0.1 $NM_PORT > /tmp/client_read.log 2>&1

# Check if file content was displayed
if grep -q "Hello from Milestone 2" /tmp/client_read.log; then
    echo -e "${GREEN}✓ File content read and displayed successfully${NC}"
else
    echo -e "${RED}✗ File content was not read${NC}"
    echo "Client read log:"
    cat /tmp/client_read.log
    kill $NM_PID $SS_PID 2>/dev/null
    exit 1
fi

# Cleanup
echo -e "${YELLOW}[Step 4] Cleaning up processes...${NC}"
kill $NM_PID $SS_PID 2>/dev/null
sleep 1

echo -e "${YELLOW}========================================${NC}"
echo -e "${GREEN}✓ Milestone 2 - All tests PASSED!${NC}"
echo -e "${YELLOW}========================================${NC}"

# Show logs for verification
echo -e "\n${YELLOW}Logs for verification:${NC}"
echo -e "${YELLOW}--- Name Server Log ---${NC}"
tail -20 /tmp/nm.log
echo -e "\n${YELLOW}--- Storage Server Log ---${NC}"
tail -20 /tmp/ss.log
echo -e "\n${YELLOW}--- Client Create Log ---${NC}"
tail -10 /tmp/client_create.log
echo -e "\n${YELLOW}--- Client Read Log (first 20 lines) ---${NC}"
head -20 /tmp/client_read.log

exit 0
