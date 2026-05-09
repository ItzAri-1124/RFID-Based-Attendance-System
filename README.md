The system is built using an ESP32 microcontroller integrated with an MFRC522 RFID reader.
Each student is assigned a unique RFID card, and attendance is automatically recorded when the
card is scanned. The system processes the UID, verifies it with stored student data, and updates
attendance records accordingly. It also includes a web-based dashboard that allows
administrators to register students, view attendance history, manage records, and download data
in CSV format. All data is stored locally using the LittleFS file system.

This system offers improved accuracy, reduces manual effort, and prevents proxy attendance. It
is cost-effective, easy to deploy, and suitable for classrooms, laboratories, and offices. The
project demonstrates the practical application of IoT and embedded systems in solving realworld problems and highlights the potential of smart technologies in modern attendance
management systems.

Keywords: Internet of Things (IoT), RFID, ESP32, Smart Attendance System, MFRC522,
Embedded Systems, Web Server, Automation, Digital Attendance, Wireless Communication,
LittleFS

Components used: MFRC522-RFID Scanner, ESP32, Jumper Wires, 1x Micro-USB Cable
Software used to code: Visual Studio Code, PlatformIO
