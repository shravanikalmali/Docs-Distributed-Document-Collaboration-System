#!/bin/bash

echo "============================================================================"
echo "COMPREHENSIVE READ/CREATE/WRITE TEST SUITE"
echo "============================================================================"
echo
echo "This test verifies:"
echo "  - Example 2: READ file content"
echo "  - Example 3: CREATE new file and VIEW update"
echo "  - Example 4: WRITE operations (insertion, appending, multiple ops)"
echo "  - Sentence boundary validation"
echo "  - Word index validation"
echo
echo "============================================================================"
echo

cd /home/shravanikalmali/Desktop/18_nov_osn_course_project/course-project-blue-screen-of-death

# === SETUP: Create initial files ===
echo "SETUP: Creating initial test files"
echo "=========================================="
(
echo "testuser"
sleep 1

echo "CREATE wowee.txt"
sleep 1

echo "WRITE wowee.txt 0"
sleep 1
echo "1 OSN assignments are so fun"
sleep 0.5
echo "ETIRW"
sleep 2

echo "CREATE nuh_uh.txt"
sleep 1

echo "WRITE nuh_uh.txt 0"
sleep 1
echo "1 I love doing them."
sleep 0.5
echo "ETIRW"
sleep 2

echo "EXIT"
) | timeout 30 ./client 127.0.0.1 9999 2>&1 | grep -E "created|Write Successful" 

echo
echo "=========================================="
echo "MAIN TESTS: Testing all READ/CREATE/WRITE scenarios"
echo "=========================================="
echo

(
echo "mainuser"
sleep 1

echo "=== TEST 1: READ existing file ==="
echo "READ wowee.txt"
sleep 2

echo "=== TEST 2: CREATE new file ==="
echo "CREATE mouse.txt"
sleep 1

echo "=== TEST 3: VIEW to verify new file ==="
echo "VIEW"
sleep 2

echo "=== TEST 4: WRITE to sentence 0 (new file) ==="
echo "WRITE mouse.txt 0"
sleep 1
echo "1 Im just a mouse."
sleep 0.5
echo "ETIRW"
sleep 2

echo "=== TEST 5: READ after first write ==="
echo "READ mouse.txt"
sleep 2

echo "=== TEST 6: WRITE to sentence 1 (appending) ==="
echo "WRITE mouse.txt 1"
sleep 1
echo "1 I dont like PNS"
sleep 0.5
echo "ETIRW"
sleep 2

echo "=== TEST 7: READ after appending ==="
echo "READ mouse.txt"
sleep 2

echo "=== TEST 8: TRY WRITE to sentence 2 (should FAIL - incomplete prev) ==="
echo "WRITE mouse.txt 2"
sleep 3
echo "This should fail and timeout or error"
sleep 1
echo "ETIRW"
sleep 2

echo "=== TEST 9: WRITE to sentence 1 with INSERT at position 3 ==="
echo "WRITE mouse.txt 1"
sleep 1
echo "3 T-T"
sleep 0.5
echo "ETIRW"
sleep 2

echo "=== TEST 10: READ after word insertion ==="
echo "READ mouse.txt"
sleep 2

echo "=== TEST 11: WRITE multiple insertions to sentence 0 ==="
echo "WRITE mouse.txt 0"
sleep 1
echo "4 deeply mistaken hollow lil gei-fwen"
sleep 0.5
echo "6 pocket-sized"
sleep 0.5
echo "ETIRW"
sleep 2

echo "=== TEST 12: READ after multiple insertions ==="
echo "READ mouse.txt"
sleep 2

echo "=== TEST 13: WRITE with sentence delimiter insertion ==="
echo "WRITE mouse.txt 1"
sleep 1
echo "5 and T-T. aaaah"
sleep 0.5
echo "0 But,"
sleep 0.5
echo "ETIRW"
sleep 2

echo "=== TEST 14: READ final result ==="
echo "READ mouse.txt"
sleep 2

echo "EXIT"
) | timeout 120 ./client 127.0.0.1 9999 2>&1 | tee comprehensive_read_write_test.txt

echo
echo "============================================================================"
echo "TEST RESULTS ANALYSIS"
echo "============================================================================"
echo

# Parse test results
echo "📊 TEST EXECUTION SUMMARY:"
echo

if grep -q "File 'mouse.txt' created successfully" comprehensive_read_write_test.txt; then
    echo "  ✅ TEST 2 PASSED: File created successfully"
else
    echo "  ❌ TEST 2 FAILED: File creation"
fi

if grep -q "Im just a mouse\." comprehensive_read_write_test.txt; then
    echo "  ✅ TEST 4/5 PASSED: First write successful"
else
    echo "  ❌ TEST 4/5 FAILED: First write"
fi

if grep -q "I dont like PNS" comprehensive_read_write_test.txt; then
    echo "  ✅ TEST 6/7 PASSED: Sentence appending successful"
else
    echo "  ❌ TEST 6/7 FAILED: Sentence appending"
fi

if grep -q "Previous sentence not terminated\|Sentence index out of range" comprehensive_read_write_test.txt; then
    echo "  ✅ TEST 8 PASSED: Sentence validation working (error thrown)"
else
    echo "  ⚠️  TEST 8 WARNING: Sentence validation may not have been triggered"
fi

echo
echo "📝 FILE CONTENT VERIFICATION:"
echo

echo "  Initial READ wowee.txt:"
grep -A 3 "TEST 1: READ" comprehensive_read_write_test.txt | grep -v "^--" | head -2

echo
echo "  After first WRITE (should be: Im just a mouse.):"
grep -A 2 "TEST 5: READ" comprehensive_read_write_test.txt | grep -v "^--" | head -1

echo
echo "  After appending (should be: Im just a mouse. I dont like PNS):"
grep -A 2 "TEST 7: READ" comprehensive_read_write_test.txt | grep -v "^--" | head -2

echo
echo "  After word insertion (should be: Im just a mouse. I dont like T-T PNS):"
grep -A 2 "TEST 10: READ" comprehensive_read_write_test.txt | grep -v "^--" | head -2

echo
echo "  After multiple insertions:"
grep -A 2 "TEST 12: READ" comprehensive_read_write_test.txt | grep -v "^--" | head -2

echo
echo "============================================================================"
echo "ERROR HANDLING VERIFICATION"
echo "============================================================================"
echo

if grep -q "ERROR\|error" comprehensive_read_write_test.txt; then
    echo "  ✅ Error messages detected in output"
    echo "  Errors found:"
    grep -i "ERROR\|error" comprehensive_read_write_test.txt | head -5
else
    echo "  ℹ️  No errors detected (system may be handling edge cases gracefully)"
fi

echo
echo "============================================================================"
echo "WRITE OPERATIONS VERIFICATION"
echo "============================================================================"
echo

WRITE_SUCCESS=$(grep -c "Write Successful" comprehensive_read_write_test.txt)
echo "  Total successful writes: $WRITE_SUCCESS"
echo "  Expected: 8-9 successful writes"

echo
echo "============================================================================"
echo "✅ TEST COMPLETE - Check results above"
echo "============================================================================"
echo
echo "Full output saved to: comprehensive_read_write_test.txt"
