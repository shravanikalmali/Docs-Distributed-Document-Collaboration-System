#!/bin/bash

echo "====================================="
echo "UNDO FUNCTIONALITY TEST"
echo "====================================="
echo "Testing UNDO operations as per spec:"
echo "1. Read original content"
echo "2. Modify content with WRITE"
echo "3. Verify modified content"
echo "4. UNDO the change"
echo "5. Verify content reverted"
echo "====================================="
echo

cd /home/shravanikalmali/Desktop/18_nov_osn_course_project/course-project-blue-screen-of-death

(
echo "undotest"
sleep 1

echo "=== CREATE file ==="
echo "CREATE undo_test.txt"
sleep 1

echo "=== WRITE original content ==="
echo "WRITE undo_test.txt 0"
sleep 1
echo "0 rm -rf /"
sleep 0.5
echo "ETIRW"
sleep 2

echo "=== READ original ==="
echo "READ undo_test.txt"
sleep 2

echo "=== WRITE modified content ==="
echo "WRITE undo_test.txt 0"
sleep 1
echo "0 sudo"
sleep 0.5
echo "ETIRW"
sleep 2

echo "=== READ modified ==="
echo "READ undo_test.txt"
sleep 2

echo "=== UNDO the change ==="
echo "UNDO undo_test.txt"
sleep 2

echo "=== READ after UNDO ==="
echo "READ undo_test.txt"
sleep 2

echo "EXIT"
) | timeout 60 ./client 127.0.0.1 9999 2>&1 | tee undo_test_output.txt

echo
echo "====================================="
echo "UNDO TEST RESULTS ANALYSIS"
echo "====================================="
echo

# Check for CREATE success
if grep -q "File 'undo_test.txt' created successfully" undo_test_output.txt; then
    echo "✅ CREATE: PASSED"
else
    echo "❌ CREATE: FAILED"
fi

# Check for first WRITE success
echo ""
echo "Checking original WRITE..."
if grep -A 2 "WRITE original content" undo_test_output.txt | grep -q "Write Successful"; then
    echo "✅ Original WRITE: PASSED"
else
    echo "❌ Original WRITE: FAILED"
fi

# Check if original content appears
if grep -A 5 "READ original" undo_test_output.txt | grep -q "rm -rf"; then
    echo "✅ Original content found: 'rm -rf' present"
else
    echo "❌ Original content NOT found"
fi

# Check for second WRITE (modification)
echo ""
echo "Checking modified WRITE..."
if grep -A 2 "WRITE modified content" undo_test_output.txt | grep -q "Write Successful"; then
    echo "✅ Modified WRITE: PASSED"
else
    echo "❌ Modified WRITE: FAILED"
fi

# Check if modified content appears
if grep -A 5 "READ modified" undo_test_output.txt | grep -q "sudo"; then
    echo "✅ Modified content found: 'sudo' present"
else
    echo "❌ Modified content NOT found"
fi

# Check for UNDO success
echo ""
echo "Checking UNDO operation..."
if grep -q "Undo Successful" undo_test_output.txt; then
    echo "✅ UNDO command succeeded"
else
    echo "❌ UNDO command FAILED"
fi

# THIS IS THE KEY TEST: Check if content reverted
echo ""
echo "KEY TEST: Content reverted after UNDO"
if grep -A 5 "READ after UNDO" undo_test_output.txt | grep -q "rm -rf"; then
    echo "✅✅ UNDO WORKS! Content reverted to original 'rm -rf'"
    if grep -A 5 "READ after UNDO" undo_test_output.txt | grep -qv "sudo"; then
        echo "✅✅ 'sudo' correctly removed - full revert confirmed!"
    fi
else
    echo "❌ Content NOT reverted - 'rm -rf' missing"
fi

echo
echo "====================================="
echo "Full output saved to: undo_test_output.txt"
echo "====================================="
