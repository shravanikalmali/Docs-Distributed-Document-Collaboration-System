#!/bin/bash

# Test script for Docs++ Phase 0 - Registration Test (Milestone 1)
# This script starts NM, 2 SSs, and 1 client, then verifies the logs

set -e

PROJECT_DIR="/home/shravanikalmali/Desktop/osn_course_project/course-project-blue-screen-of-death"

echo "=========================================="
echo "Docs++ Phase 0 - Milestone 1 Test"
echo "=========================================="
echo ""

# Make sure we're in the right directory
cd "$PROJECT_DIR"

# Clean old logs and build directories
echo "[1/5] Cleaning old logs..."
rm -f nameserver.log storage_ss1.log storage_ss2.log client.log
echo "Done"
echo ""

# Verify build
echo "[2/5] Verifying build..."
if [ ! -f nameserver ] || [ ! -f storage ] || [ ! -f client ]; then
    echo "Build files missing. Running make..."
    make
fi
echo "Done"
echo ""

# Create storage directories
echo "[3/5] Creating storage directories..."
mkdir -p ss1_storage ss2_storage
echo "Done"
echo ""

# Start Name Server in background
echo "[4/5] Starting Name Server on port 9999..."
timeout 10 ./nameserver 9999 2>&1 &
NM_PID=$!
sleep 2
echo "Name Server PID: $NM_PID"
echo ""

# Start first Storage Server in background
echo "[5a/5] Starting Storage Server 1 on port 8000..."
timeout 10 ./storage ss1 127.0.0.1 9999 8000 ./ss1_storage 2>&1 &
SS1_PID=$!
sleep 2
echo "Storage Server 1 PID: $SS1_PID"
echo ""

# Start second Storage Server in background
echo "[5b/5] Starting Storage Server 2 on port 8001..."
timeout 10 ./storage ss2 127.0.0.1 9999 8001 ./ss2_storage 2>&1 &
SS2_PID=$!
sleep 2
echo "Storage Server 2 PID: $SS2_PID"
echo ""

# Give servers time to register
sleep 3

# Test with a client (provide input and exit immediately)
echo "[6/6] Starting Client and testing registration..."
echo "EXIT" | timeout 5 ./client 127.0.0.1 9999 2>&1 || true
sleep 2
echo ""

# Kill all background processes
echo "Terminating servers..."
kill $NM_PID 2>/dev/null || true
kill $SS1_PID 2>/dev/null || true
kill $SS2_PID 2>/dev/null || true
sleep 1

echo ""
echo "=========================================="
echo "TEST RESULTS"
echo "=========================================="
echo ""

# Check Name Server log
echo "[LOG] Name Server (nameserver.log):"
echo "---"
if [ -f nameserver.log ]; then
    grep -E "(starting|Registration|registered|Client|listening)" nameserver.log || echo "No matches found"
else
    echo "Log file not found!"
fi
echo ""

# Check Storage Server 1 log
echo "[LOG] Storage Server 1 (storage_ss1.log):"
echo "---"
if [ -f storage_ss1.log ]; then
    grep -E "(starting|registering|Successfully|listening)" storage_ss1.log || echo "No matches found"
else
    echo "Log file not found!"
fi
echo ""

# Check Storage Server 2 log
echo "[LOG] Storage Server 2 (storage_ss2.log):"
echo "---"
if [ -f storage_ss2.log ]; then
    grep -E "(starting|registering|Successfully|listening)" storage_ss2.log || echo "No matches found"
else
    echo "Log file not found!"
fi
echo ""

# Check Client log
echo "[LOG] Client (client.log):"
echo "---"
if [ -f client.log ]; then
    grep -E "(starting|registered|Welcome)" client.log || echo "No matches found"
else
    echo "Log file not found!"
fi
echo ""

echo "=========================================="
echo "Milestone 1 Test Complete!"
echo "=========================================="
echo ""
echo "EXPECTED RESULTS:"
echo "✓ Name Server accepts 2 Storage Server registrations"
echo "✓ Both Storage Servers successfully register"
echo "✓ Client successfully registers"
echo "✓ All log files contain appropriate messages"
echo ""
