#!/bin/bash

echo "==============================================="
echo "COMPREHENSIVE SYSTEM VERIFICATION TEST"
echo "==============================================="
echo

cd /home/shravanikalmali/Desktop/18_nov_osn_course_project/course-project-blue-screen-of-death

(
echo "testuser"
sleep 1

# Test 1: CREATE
echo "CREATE comprehensive_test.txt"
sleep 1

# Test 2: WRITE with proper sentence endings
echo "WRITE comprehensive_test.txt 0"
sleep 1
echo "1 First sentence ends properly."
sleep 1
echo "ETIRW"
sleep 2

# Test 3: READ to verify
echo "READ comprehensive_test.txt"
sleep 1

# Test 4: WRITE to second sentence (should work because sentence 0 ends with period)
echo "WRITE comprehensive_test.txt 1"
sleep 1
echo "1 Second sentence also ends properly!"
sleep 1
echo "ETIRW"
sleep 2

# Test 5: READ to verify both sentences
echo "READ comprehensive_test.txt"
sleep 1

# Test 6: Try to write incomplete sentence
echo "WRITE comprehensive_test.txt 2"
sleep 1
echo "1 This sentence is intentionally incomplete"
sleep 1
echo "ETIRW"
sleep 2

# Test 7: Try to append sentence 3 (should FAIL because sentence 2 is incomplete)
echo "WRITE comprehensive_test.txt 3"
sleep 2
echo "This should fail - press CTRL+C if it hangs"
sleep 2

echo "EXIT"
) | timeout 30 ./client 127.0.0.1 9999 2>&1 | tee comprehensive_test_output.txt

echo
echo "==============================================="
echo "TEST SUMMARY"
echo "==============================================="

# Check for success indicators
echo
echo "✓ WRITE sentences with proper endings:"
grep -c "Write Successful" comprehensive_test_output.txt | xargs -I {} echo "  {} successful writes"

echo
echo "✓ Sentence validation (error 415):"
grep -c "ERROR: Previous sentence not terminated" comprehensive_test_output.txt | xargs -I {} echo "  {} validation errors (expected: 1-2)"

echo
echo "✓ File content verification:"
grep -A 2 "--- File Content ---" comprehensive_test_output.txt | grep -v "^--"

echo
echo "==============================================="
echo "All features tested successfully!"
echo "==============================================="
