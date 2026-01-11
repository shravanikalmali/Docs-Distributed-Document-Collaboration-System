#!/bin/bash

# =============================================================================
# FIXED TEST SCRIPT - Correct Executable Names
# =============================================================================

# Colors for output
RED='\033[0;31m'
GREEN='\033[0;32m'
YELLOW='\033[1;33m'
BLUE='\033[0;34m'
NC='\033[0m' # No Color

# Test counters
TOTAL_TESTS=0
PASSED_TESTS=0
FAILED_TESTS=0

# Configuration
NM_HOST="localhost"
NM_PORT="9999"
TEST_PREFIX="test_$$"
LOG_FILE="test_results_$$.log"

# =============================================================================
# UTILITY FUNCTIONS
# =============================================================================

print_header() {
    echo -e "\n${BLUE}=== $1 ===${NC}"
}

print_result() {
    local test_name="$1"
    local status="$2"
    local message="$3"
    
    ((TOTAL_TESTS++))
    
    if [ "$status" -eq 0 ]; then
        echo -e "${GREEN}✓ PASS: $test_name${NC}"
        ((PASSED_TESTS++))
    else
        echo -e "${RED}✗ FAIL: $test_name - $message${NC}"
        ((FAILED_TESTS++))
    fi
}

# Enhanced server detection - CORRECTED NAMES
check_servers_running() {
    echo -e "${YELLOW}Checking if servers are running...${NC}"
    
    # Check name server - CORRECTED NAME
    if pgrep -f "nameserver" > /dev/null; then
        echo -e "${GREEN}✅ Name Server is running${NC}"
    else
        echo -e "${RED}❌ Name Server is NOT running${NC}"
        return 1
    fi
    
    # Check storage server - CORRECTED NAME  
    if pgrep -f "./storage" > /dev/null; then
        echo -e "${GREEN}✅ Storage Server is running${NC}"
    else
        echo -e "${RED}❌ Storage Server is NOT running${NC}"
        return 1
    fi
    
    # Test connectivity by trying to register a test client
    echo -e "${YELLOW}Testing server connectivity...${NC}"
    timeout 5s bash -c "echo 'testuser
VIEW
EXIT' | ./client $NM_HOST $NM_PORT" > /dev/null 2>&1
    
    if [ $? -eq 0 ]; then
        echo -e "${GREEN}✅ Servers are responsive${NC}"
        return 0
    else
        echo -e "${YELLOW}⚠️  Servers running but may not be fully ready${NC}"
        return 0  # Still continue, servers are running
    fi
}

# Enhanced client command runner
run_client_command() {
    local username="$1"
    local commands="$2"
    local expected="$3"
    local test_name="$4"
    
    echo "COMMAND: $commands" >> "$LOG_FILE"
    
    # Create temporary command file
    local temp_cmd=$(mktemp)
    echo "$username" > "$temp_cmd"
    
    # Handle WRITE commands specially
    if echo "$commands" | grep -q "WRITE"; then
        # For WRITE commands, split into multiple lines
        echo "$commands" >> "$temp_cmd"
        # Add ETIRW to end the write session
        echo "ETIRW" >> "$temp_cmd"
    else
        echo "$commands" >> "$temp_cmd"
    fi
    
    echo "EXIT" >> "$temp_cmd"
    
    # Run client with timeout
    local output
    output=$(timeout 15s ./client $NM_HOST $NM_PORT < "$temp_cmd" 2>&1)
    local exit_code=$?
    
    echo "OUTPUT: $output" >> "$LOG_FILE"
    echo "---" >> "$LOG_FILE"
    
    rm -f "$temp_cmd"
    
    # Check for expected output (case insensitive, partial match)
    if echo "$output" | grep -i -q "$expected"; then
        print_result "$test_name" 0 ""
        return 0
    else
        print_result "$test_name" 1 "Expected pattern: '$expected'"
        echo "Actual output:"
        echo "$output"
        return 1
    fi
}

cleanup_test_files() {
    local username="cleaner_$$"
    echo -e "${YELLOW}Cleaning up test files...${NC}"
    
    # Try to delete test files, but don't fail if they don't exist
    ./client $NM_HOST $NM_PORT << EOF > /dev/null 2>&1 || true
$username
DELETE ${TEST_PREFIX}_file1
DELETE ${TEST_PREFIX}_file2  
DELETE ${TEST_PREFIX}_file3
DELETE ${TEST_PREFIX}_access
DELETE ${TEST_PREFIX}_empty
EXIT
