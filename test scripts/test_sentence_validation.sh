#!/bin/bash

cd /home/shravanikalmali/Desktop/18_nov_osn_course_project/course-project-blue-screen-of-death

echo "=== Testing Sentence Completion Validation ==="
echo

(
echo "user10"
sleep 1

echo "CREATE test_file.txt"
sleep 1

echo "WRITE test_file.txt 0"
sleep 1
echo "1 This is the first sentence."
sleep 1
echo "ETIRW"
sleep 1

echo "READ test_file.txt"
sleep 1

echo "WRITE test_file.txt 1"
sleep 1
echo "1 This is incomplete"
sleep 1
echo "ETIRW"
sleep 1

echo "READ test_file.txt"
sleep 1

echo "WRITE test_file.txt 2"
sleep 3
echo "Should fail because sentence 1 doesn't end with . ! or ?"
sleep 1

echo "EXIT"
) | ./client 127.0.0.1 9999 2>&1 | tee test_output.txt

echo
echo "=== Test Complete ==="
grep -i "error\|415\|out of range\|not terminated" test_output.txt | head -5
