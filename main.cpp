    #include <WiFi.h>
    #include <WebServer.h>
    #include <SPI.h>
    #include <MFRC522.h>
    #include <Wire.h>
    #include <LiquidCrystal_I2C.h>
    #include <LittleFS.h>
    #include <ArduinoJson.h>
    #include <time.h>
    #include <DNSServer.h>

    #define SS_PIN 5
    #define RST_PIN 27

    bool shouldRestart = false;
    bool lcdAvailable = false;
    MFRC522 rfid(SS_PIN,RST_PIN);
    LiquidCrystal_I2C lcd(0x27,16,2);
    WebServer server(80);
    DNSServer dnsServer;

    String sta_ssid="TNDA_23759";
    String sta_password="+9180966911711";

    String ap_ssid="ESP32_Attendance";
    String ap_password="12345678";

    String adminUser="admin";
    String adminPass="admin123";
    bool isLoggedIn=false;

    bool registrationLock = false;
    unsigned long registrationStart = 0;

    struct Student{
    String uid;
    String name;
    String enroll;
    int totalAttendance;
    bool presentToday;
    };

    Student students[50];
    int studentCount=0;

    String pendingUID="";
    String lastScannedName="None";
    String lastScannedEnroll="";
    String lastStatus="";
    int currentDay=-1;
    String lastUID="";
    unsigned long lastScanTime=0;

    /* -------------------- LCD SAFE HELPERS -------------------- */

void lcdSafeClear(){
    if(lcdAvailable) lcd.clear();
}

void lcdSafePrintText(const String &text){
    if(lcdAvailable) lcd.print(text);
}

void lcdSafePrint(String line1, String line2=""){
    if(!lcdAvailable) return;

    lcd.clear();
    lcd.print(line1);

    if(line2 != ""){
        lcd.setCursor(0,1);
        lcd.print(line2);
    }
}

/* -------------------- FUNCTION DECLARATIONS -------------------- */

    void saveStudents();
    void loadStudents();
    void logAttendance(String uid, String name, String enroll);
    void resetDaily();
    void checkDay();
    String studentHTML();
    String dashboard();
    void handleHistory();
    void handleChart();
    void handleDownload();
    void registerStudent();
    void importCSV();
    void scanRFID();
    void attendancePage();
    void attendanceData();
    void manageStudentsPage();

    /* -------------------- LOGIN PAGE -------------------- */

    void loginPage(){
    String page = R"rawliteral(
    <html>
    <head>
    <style>
    body{font-family:Arial;background:#0f172a;color:white;text-align:center;}
    .box{width:300px;margin:auto;margin-top:100px;background:#1e293b;padding:20px;border-radius:10px;}
    input{padding:8px;margin:8px;width:80%;}
    button{padding:10px;background:#38bdf8;border:none;border-radius:6px;cursor:pointer;}
    </style>
    </head>
    <body>
    <div class="box">
    <h2>Admin Login</h2>
    <form action="/login" method="POST">
    <input name="user" placeholder="Username"><br>
    <input type="password" name="pass" placeholder="Password"><br>
    <button type="submit">Login</button>
    </form>
    </div>
    </body>
    </html>
    )rawliteral";

    server.send(200,"text/html",page);
    }

    /* -------------------- LOGIN -------------------- */

    void handleLogin(){
    String user = server.arg("user");
    String pass = server.arg("pass");

    if(user==adminUser && pass==adminPass){
    isLoggedIn=true;
    server.sendHeader("Location","/");
    server.send(302,"");
    }
    else{
    server.send(200,"text/html","<h2>Login Failed</h2>");
    }
    }

    void logout(){
    isLoggedIn=false;
    server.sendHeader("Location","/");
    server.send(302,"");
    }

    /* -------------------- REGISTER PAGE -------------------- */

    void registerPage(){

    if(pendingUID==""){
        server.send(200, "text/html","<h2>No card scanned</h2>");
        return;
    }

    if(!registrationLock){
    registrationLock = true;
    registrationStart = millis();
    }

    lcdSafePrint("Registration", "Please Wait");

    String page="<html><body style='font-family:Arial;background:#0f172a;color:white;text-align:center;'>";

    page+="<h2>Register New Card</h2>";
    page+="UID: "+pendingUID+"<br><br>";

    page+="<form action='/register' method='POST' autocomplete='off'>";
    page+="<input type='hidden' name='uid' value='"+pendingUID+"'>";

    page+="Name:<br><input name='name'><br><br>";
    page+="Enrollment:<br><input name='enroll'><br><br>";
    page+="<button type='submit'>Register Student</button>";
    page+="</form>";
    page+="<br><br>";
    page+="<button onclick=\"fetch('/cancelRegistration')\">Cancel</button>";
    
    page+="<script>";
    page+="let submitted = false;";

    page+="function cancelReg(){";
    page+="if(!submitted){";
    page+="navigator.sendBeacon('/cancelRegistration');";
    page+="}";
    page+="}";

    page+="window.addEventListener('beforeunload', cancelReg);";
    page+="window.addEventListener('pagehide', cancelReg);";

    page+="document.querySelector('form').addEventListener('submit', function(){";
    page+="submitted = true;";
    page+="this.querySelector('button').disabled = true;";
    page+="});";

    page+="</script>";

    page+="</body></html>";

    server.send(200,"text/html",page);
    }

    /* -------------------- DELETE STUDENT -------------------- */

    void deleteStudent(){

    if(!isLoggedIn){
        server.sendHeader("Location","/");
        server.send(302,"");
        return;
    }
    int id=server.arg("id").toInt();

    if(id>=0 && id<studentCount){
    
    File f = LittleFS.open("/attendance.csv", "a");
    if(!f){
    Serial.println("File open failed");
    return;
    }
    f.print("REMOVED,");
    f.print(students[id].uid);
    f.print(",");
    f.print(students[id].name);
    f.print(",");
    f.print(students[id].enroll);
    f.print(",0");
    f.println();
    
    for(int i=id;i<studentCount-1;i++){
    students[i]=students[i+1];
    }

    studentCount--;
    saveStudents();
    }

    server.sendHeader("Location","/manage");
    server.send(302,"");
    }

    /* -------------------- STORAGE -------------------- */

    void saveStudents(){
    DynamicJsonDocument doc(2048);
    JsonArray arr=doc.to<JsonArray>();

    for(int i=0;i<studentCount;i++){
    JsonObject s=arr.add<JsonObject>();
    s["uid"]=students[i].uid;
    s["name"]=students[i].name;
    s["enroll"]=students[i].enroll;
    s["total"]=students[i].totalAttendance;
    }

    File f=LittleFS.open("/students.json","w");
    if(!f){
    Serial.println("Failed to save students!");
    return;
    }
    serializeJson(doc,f);
    f.close();
    }

    void loadStudents(){
    if(!LittleFS.exists("/students.json")) return;

    File f=LittleFS.open("/students.json","r");
    DynamicJsonDocument doc(2048);

    if(deserializeJson(doc,f)){
    f.close();
    return;
    }

    JsonArray arr=doc.as<JsonArray>();
    studentCount=0;

    for(JsonObject s:arr){
    students[studentCount].uid=s["uid"].as<String>();
    students[studentCount].name=s["name"].as<String>();
    students[studentCount].enroll=s["enroll"].as<String>();
    students[studentCount].totalAttendance=s["total"]|0;
    students[studentCount].presentToday=false;
    studentCount++;
    if(studentCount>=50) break;
    }

    f.close();
    }

    /* -------------------- ATTENDANCE LOG -------------------- */

    void logAttendance(String uid, String name, String enroll){

    File f=LittleFS.open("/attendance.csv","a");
    if(!f){
        Serial.println("File open failed");
        return;
    }

    time_t now=time(nullptr);

    f.print("ATTEND,");
    f.print(uid);
    f.print(",");   
    f.print(name);
    f.print(",");
    f.print(enroll);
    f.print(",");
    f.println(now);

    f.close();
}

    /* -------------------- DAILY RESET -------------------- */

    void resetDaily(){
    for(int i=0;i<studentCount;i++)
    students[i].presentToday=false;
    }

    void checkDay(){

    time_t now=time(nullptr);
    struct tm *t=localtime(&now);

    if(currentDay==-1) currentDay=t->tm_mday;

    if(t->tm_mday!=currentDay){
    currentDay=t->tm_mday;
    resetDaily();
    }
    }

    /* -------------------- STUDENT LIST -------------------- */

    String studentHTML(){

    String html="";

    for(int i=0;i<studentCount;i++){

    html+="<div>";
    html+=students[i].name;
    html+=" ("+students[i].enroll+") ";

    if(students[i].presentToday)
    html+="<span style='color:lime'>Present</span>";
    else
    html+="<span style='color:red'>Absent</span>";

    html+=" <a href='/delete?id="+String(i)+"'><button>Delete</button></a>";
    html+="</div>";
    }

    if(pendingUID!="" && !registrationLock){
    html+="REDIRECT_REGISTER";
    }

    return html;
    }

    /* -------------------- DASHBOARD -------------------- */

    String dashboard(){
    return R"rawliteral(
    <html>
    <head>
    <meta name="viewport" content="width=device-width, initial-scale=1">

    <style>
    body{
        margin:0;
        font-family:Arial;
        background:#0f172a;
        color:white;
    }

    .header{
        padding:15px;
        background:#1e293b;
        font-size:22px;
        font-weight:bold;
    }

    .container{
        padding:15px;
    }

    .card{
        background:#1e293b;
        padding:15px;
        margin-bottom:15px;
        border-radius:10px;
    }

    .btn{
        display:inline-block;
        padding:10px 15px;
        margin:5px;
        background:#38bdf8;
        color:black;
        border:none;
        border-radius:6px;
        font-weight:bold;
        cursor:pointer;
    }

    .btn:hover{
        background:#0ea5e9;
    }

    .grid{
        display:grid;
        grid-template-columns:1fr 1fr;
        gap:10px;
    }

    .scan{
        font-size:18px;
        padding:10px;
    }
    </style>

    <script>
    function refresh(){
        fetch('/students')
        .then(r=>r.text())
        .then(d=>{
            if(d.includes("REDIRECT_REGISTER")){
                window.location = "/registerPage";
                return;
            }
        });

        fetch('/lastscan')
        .then(r=>r.text())
        .then(d=>{
            document.getElementById("scan").innerHTML=d;
        });
    }

    setInterval(refresh,1000);
    window.onload=refresh;
    </script>

    </head>

    <body>

    <div class="header">
    RFID Attendance System
    </div>

    <div class="container">

    <div class="card">
    <h3>Last Scan</h3>
    <div id="scan" class="scan">Loading...</div>
    </div>

    <div class="card">
    <h3>Controls</h3>

    <div class="grid">
    <a href="/attendance"><button class="btn">Live</button></a>
    <a href="/manage"><button class="btn">Students</button></a>
    <a href="/history"><button class="btn">History</button></a>
    <a href="/chart"><button class="btn">Graph</button></a>
    <a href="/download"><button class="btn">Download</button></a>
    <a href="/settings"><button class="btn">Settings</button></a>
    </div>

    <br>
    <a href="/logout"><button class="btn" style="background:#ef4444;color:white;">Logout</button></a>

    </div>

    </div>

    </body>
    </html>
    )rawliteral";
}

    /* -------------------- HISTORY -------------------- */

    void handleHistory(){

    if(!LittleFS.exists("/attendance.csv")){
        server.send(200,"text/html","<h2>No history available</h2>");
        return;
    }

    File f = LittleFS.open("/attendance.csv","r");

    String page = "<html><head>";
    page += "<style>";
    page += "body{font-family:Arial;background:#0f172a;color:white;text-align:center;}";
    page += "table{margin:auto;border-collapse:collapse;width:90%;}";
    page += "th,td{border:1px solid #555;padding:10px;}";
    page += "th{background:#1e293b;}";
    page += "</style></head><body>";

    page += "<h2>Attendance History</h2>";
    page += "<table>";
    page += "<tr><th>UID</th><th>Name</th><th>Enrollment</th><th>Time</th></tr>";

    while(f.available()){

        String line = f.readStringUntil('\n');
        line.trim();

        if(line.length()==0) continue;

        if(line.startsWith("TYPE")) continue;
        // Handle REMOVED entries

        int c0 = line.indexOf(',');
        int c1 = line.indexOf(',', c0+1);
        int c2 = line.indexOf(',', c1+1);
        int c3 = line.indexOf(',', c2+1);

        if(c0<0 || c1<0 || c2<0 || c3<0) continue;

        String type = line.substring(0,c0);
        String uid = line.substring(c0+1,c1);
        String name = line.substring(c1+1,c2);
        String enroll = line.substring(c2+1,c3);
        String timeStr = line.substring(c3+1);

        if(type=="REMOVED"){
        page += "<tr style='color:red;'>";
        page += "<td>"+uid+"</td>";
        page += "<td>"+name+" (Removed)</td>";
        page += "<td>"+enroll+"</td>";
        page += "<td>—</td>";
        page += "</tr>";
        continue;
        }

        time_t rawTime = timeStr.toInt();
        struct tm* t = localtime(&rawTime);

        char buffer[30];
        strftime(buffer, sizeof(buffer), "%d-%m-%Y %H:%M:%S", t);

        page += "<tr>";
        page += "<td>"+uid+"</td>";
        page += "<td>"+name+"</td>";
        page += "<td>"+enroll+"</td>";
        page += "<td>"+String(buffer)+"</td>";
        page += "</tr>";
    }

    page += "</table>";
    page += "<br><a href='/'><button style='padding:10px;background:#38bdf8;border:none;border-radius:6px;'>Back</button></a>";
    page += "</body></html>";

    f.close();

    server.send(200,"text/html",page);
}

/* -------------------- CHART -------------------- */

void handleChart(){

    String labels="";
    String values="";

    for(int i=0;i<studentCount;i++){

        labels += "'" + students[i].name + "'";
        values += String(students[i].totalAttendance);

        if(i < studentCount-1){
            labels += ",";
            values += ",";
        }
    }

    String page="<html><head>";
    page+="<script src='/chart.js'></script>";
    page+="</head><body style='background:#0f172a;color:white;text-align:center;'>";

    page+="<h2>Attendance Graph</h2>";
    page+="<canvas id='chart' width='400' height='200'></canvas>";

    page+="<script>";
    page+="const ctx=document.getElementById('chart').getContext('2d');";
    page+="new Chart(ctx,{";
    page+="type:'bar',";
    page+="data:{";
    page+="labels:[";
    page+=labels;
    page+="],";
    page+="datasets:[{";
    page+="label:'Attendance',";
    page+="data:[";
    page+=values;
    page+="],";
    page+="backgroundColor:'rgba(56,189,248,0.8)'";
    page+="}]";
    page+="},";
    page+="options:{scales:{y:{beginAtZero:true}}}";
    page+="});";
    page+="</script>";

    page+="</body></html>";

    server.send(200,"text/html",page);
}
    /* -------------------- DOWNLOAD CSV -------------------- */

    void handleDownload(){

    if(!LittleFS.exists("/attendance.csv")){
    server.send(404,"text/plain","No attendance file");
    return;
    }

    File f=LittleFS.open("/attendance.csv","r");
    server.streamFile(f,"text/csv");
    f.close();
    }

    /* -------------------- REGISTER STUDENT -------------------- */

    void registerStudent(){

    if(studentCount>=50){
    server.send(200,"text/html","<h2>Student limit reached (50)</h2>");
    return;
    }

    String uid = server.arg("uid");

    for(int i=0;i<studentCount;i++){
    if(students[i].uid == uid){
    registrationLock = false;
    pendingUID = "";

    lcdSafePrint("Already Registered");
    delay(1500);

    if(WiFi.getMode()==WIFI_STA && WiFi.status()==WL_CONNECTED){
        lcdSafePrint("WiFi Ready", WiFi.localIP().toString());
    }else{
        lcdSafePrint("AP Mode Ready", WiFi.softAPIP().toString());
    }

    server.send(200,"text/html","<h2>Card already registered</h2>");
    return;
    }
    }

    String enroll = server.arg("enroll");
    enroll.trim();
    enroll.toUpperCase();

    for(int i=0;i<studentCount;i++){
        if(students[i].enroll == enroll){
        registrationLock = false;
        pendingUID = "";

        lcdSafePrint("Enroll Exists");
        delay(1500);

        if(WiFi.getMode()==WIFI_STA && WiFi.status()==WL_CONNECTED){
            lcdSafePrint("WiFi Ready", WiFi.localIP().toString());
        }else{
            lcdSafePrint("AP Mode Ready", WiFi.softAPIP().toString());
        }

        server.send(200,"text/html","<h2>Enrollment already exists</h2>");
        return;
        }
    }

    students[studentCount].uid=uid;
    students[studentCount].name=server.arg("name");
    students[studentCount].enroll = enroll;
    students[studentCount].totalAttendance=0;
    students[studentCount].presentToday=false;

    studentCount++;

    pendingUID="";
    registrationLock=false;

    saveStudents();

    lcdSafePrint("Registration", "Successful");
    delay(2000);

    if(WiFi.getMode()==WIFI_STA && WiFi.status()==WL_CONNECTED){
        lcdSafePrint("WiFi Ready", WiFi.localIP().toString());
    }else{
        lcdSafePrint("AP Mode Ready", WiFi.softAPIP().toString());
    }

    server.sendHeader("Location","/");
    server.send(302,"");
    
    }

    /* -------------------- IMPORT CSV -------------------- */

    void importCSV(){

    String csv=server.arg("csv");

    int start=0;

    while(true){

    int end=csv.indexOf('\n',start);
    if(end==-1) break;

    String line=csv.substring(start,end);

    int c1=line.indexOf(',');
    int c2=line.indexOf(',',c1+1);

    if(c1>0 && c2>0 && studentCount<50){

    students[studentCount].uid=line.substring(0,c1);
    students[studentCount].name=line.substring(c1+1,c2);
    students[studentCount].enroll=line.substring(c2+1);
    students[studentCount].totalAttendance=0;
    students[studentCount].presentToday=false;

    studentCount++;
    }

    start=end+1;
    }

    saveStudents();

    server.sendHeader("Location","/");
    server.send(302,"");
    }

   /* -------------------- CANCEL REGISTRATION -------------------- */

    void cancelRegistration(){

    if(registrationLock){
        lcdSafePrint("Registration", "Cancelled");
        delay(1000);
    }

    registrationLock = false;
    pendingUID = "";

    if(WiFi.getMode()==WIFI_STA && WiFi.status()==WL_CONNECTED){
        lcdSafePrint("WiFi Ready", WiFi.localIP().toString());
    }else{
        lcdSafePrint("AP Mode Ready", WiFi.softAPIP().toString());
    }

    server.send(200, "text/plain", "OK");

}
    /* -------------------- RFID SCAN -------------------- */

    void scanRFID(){

    if(!rfid.PICC_IsNewCardPresent()) return;
    if(!rfid.PICC_ReadCardSerial()) return;
    
    if(registrationLock){
        lcdSafePrint("Registration...", "In Progress");
        delay(200);
        return;
    }

    String uid="";

    for(byte i=0;i<rfid.uid.size;i++){
    if(rfid.uid.uidByte[i]<0x10) uid+="0";
    uid+=String(rfid.uid.uidByte[i],HEX);
    }

    uid.toUpperCase();

    if(uid == lastUID && millis() - lastScanTime < 2000){
        return;
    }

    lastUID = uid;
    lastScanTime = millis();

    Serial.print("Card Detected UID: ");
    Serial.println(uid);

    bool found=false;

    for(int i=0;i<studentCount;i++){

    if(uid==students[i].uid){

    if(!students[i].presentToday){

    students[i].presentToday=true;
    students[i].totalAttendance++;

    logAttendance(students[i].uid, students[i].name, students[i].enroll);

    lastStatus="Present";

    }else{
    lastStatus="Already Marked";

    lcdSafePrint("Already Marked", students[i].name);

    delay(2000);

    if(WiFi.getMode()==WIFI_STA && WiFi.status()==WL_CONNECTED){
        lcdSafePrint("WiFi Ready", WiFi.localIP().toString());
    }else{
        lcdSafePrint("AP Mode Ready", WiFi.softAPIP().toString());
    }

    rfid.PICC_HaltA();
    rfid.PCD_StopCrypto1();
    
    return;
    }

    lastScannedName=students[i].name;
    lastScannedEnroll=students[i].enroll;

    if(lcdAvailable){
        lcdSafePrint("Welcome", students[i].name);
    }

    found=true;
    break;
    }
    }

    if(!found){
    Serial.println("Unknown Card: "+uid);
    lastScannedName="Unknown Card";
    lastScannedEnroll=uid;
    lastStatus="Not Registered";
    if(!registrationLock && pendingUID == ""){
        pendingUID = uid;
    }

    lcdSafePrint("New Card", "Register Online");
    }

    unsigned long displayStart = millis();
    while(millis() - displayStart < 2000){
    server.handleClient();  // keep server alive
    }

    if(WiFi.getMode()==WIFI_STA && WiFi.status()==WL_CONNECTED){
        lcdSafePrint("WiFi Ready", WiFi.localIP().toString());
    }else{
        lcdSafePrint("AP Mode Ready", WiFi.softAPIP().toString());
    }

    rfid.PICC_HaltA();
    rfid.PCD_StopCrypto1();

    delay(50);
    }

    /* -------------------- ATTENDANCE PAGE -------------------- */

    void attendancePage(){

    String page = R"rawliteral(

    <html>
    <head>
    <meta name="viewport" content="width=device-width, initial-scale=1">
    <style>
    body{font-family:Arial;background:#0f172a;color:white;text-align:center;}
    .container{width:90%;max-width:700px;margin:auto;background:#1e293b;padding:20px;border-radius:10px;}
    </style>
    <script>
    function updateAttendance(){
    fetch('/attendanceData')
    .then(r=>r.text())
    .then(data=>{
    document.getElementById("attendance").innerHTML=data;
    });
    }
    window.onload=updateAttendance;
    setInterval(updateAttendance,1000);
    </script>
    </head>
    <body>

    <h1>Live Attendance</h1>

    <div class="container">

    <div id="attendance">Loading...</div>

    <br>

    <button onclick="window.location='/'">Back to Dashboard</button>

    </div>

    </body>
    </html>

    )rawliteral";

    server.send(200,"text/html",page);
    }

    void attendanceData(){

    String html="";

    html+="<table style='margin:auto;border-collapse:collapse;width:80%;'>";
    html+="<tr>";
    html+="<th style='border:1px solid #555;padding:10px;'>Name</th>";
    html+="<th style='border:1px solid #555;padding:10px;'>Enrollment</th>";
    html+="<th style='border:1px solid #555;padding:10px;'>Status</th>";
    html+="</tr>";

    for(int i=0;i<studentCount;i++){

    html+="<tr>";

    html+="<td style='border:1px solid #555;padding:10px;'>";
    html+=students[i].name;
    html+="</td>";

    html+="<td style='border:1px solid #555;padding:10px;'>";
    html+=students[i].enroll;
    html+="</td>";

    html+="<td style='border:1px solid #555;padding:10px;'>";

    if(students[i].presentToday)
    html+="<span style='color:lime;font-weight:bold;'>Present</span>";
    else
    html+="<span style='color:red;font-weight:bold;'>Absent</span>";

    html+="</td>";

    html+="</tr>";

    }

    html+="</table>";

    server.send(200,"text/html",html);

    }

    /* -------------------- SETUP -------------------- */
    void lastScan(){

    String html="";

    html+="<h2>Last Scan</h2>";

    html+="<div style='font-size:22px;padding:10px;'>";

    html+="Name: "+lastScannedName+"<br>";
    html+="Enrollment: "+lastScannedEnroll+"<br>";
    html+="Status: "+lastStatus;

    html+="</div>";

    server.send(200,"text/html",html);

    }

    void manageStudentsPage(){

    String page="<html><head>";

    page+="<style>";
    page+="body{font-family:Arial;background:#0f172a;color:white;text-align:center;}";
    page+="table{margin:auto;border-collapse:collapse;}";
    page+="td,th{padding:10px;border:1px solid #555;}";
    page+="button{padding:6px 10px;background:#ef4444;border:none;border-radius:6px;color:white;cursor:pointer;}";
    page+="button:hover{background:#dc2626;}";
    page+="</style>";

    page+="</head><body>";

    page+="<h1>Manage Students</h1>";

    page+="<table>";
    page+="<tr><th>Name</th><th>Enrollment</th><th>Delete</th></tr>";

    for(int i=0;i<studentCount;i++){

    page+="<tr>";

    page+="<td>"+students[i].name+"</td>";
    page+="<td>"+students[i].enroll+"</td>";

    page+="<td>";
    page+="<button onclick=\"confirmDelete("+String(i)+")\">Delete</button>";
    page+="</td>";

    page+="</tr>";
    }

    page+="</table>";

    page+="<br><br>";
    page+="<button onclick=\"window.location='/'\" style=\"background:#38bdf8\">Back</button>";
    
    page+="<script>";
    page+="function confirmDelete(id){";
    page+="if(confirm('Are you sure you want to delete this student?')){";
    page+="window.location='/delete?id='+id;";
    page+="}";
    page+="}";
    page+="</script>";
    
    page+="</body></html>";

    server.send(200,"text/html",page);

    }

    bool isLCDConnected() {
    Wire.beginTransmission(0x27);
    return (Wire.endTransmission() == 0);
}
  /*------------------Hardware Check-------------------*/
void hardwareCheck(){

    Serial.println("\n--- Hardware Check Starting ---");

    /* -------- LCD TEST -------- */
Serial.println("Checking LCD...");

    if(isLCDConnected()){
        lcd.init();
        lcd.backlight();
        lcdAvailable = true;
        lcdSafePrint("LCD OK");

        Serial.println("✅ LCD OK");
    } else {
        lcdAvailable = false;
        Serial.println("❌ LCD NOT detected!");
    }
    delay(1500);

    /* -------- RFID TEST -------- */
    lcdSafePrint("Checking RFID...");
    Serial.println("Checking RFID...");
    delay(1000);

    byte version = rfid.PCD_ReadRegister(rfid.VersionReg);
    delay(10);
    byte version2 = rfid.PCD_ReadRegister(rfid.VersionReg);

    Serial.print("RFID Version: 0x");
    Serial.println(version, HEX);

    lcdSafeClear();

    if((version == 0x00 || version == 0xFF) && 
   (version2 == 0x00 || version2 == 0xFF)){
        lcdSafePrint("RFID ERROR", "Check Wiring");

        Serial.println("❌ RFID NOT detected!");

        delay(3000);
    } else {
        lcdSafePrint("RFID OK", "Ready");

        Serial.println("✅ RFID OK");

        delay(2000);
    }

    Serial.println("--- Hardware Check Done ---\n");
}

/*------------------------Settings----------------------------*/
void settingsPage(){

    if(!isLoggedIn){
        server.sendHeader("Location","/");
        server.send(302,"");
        return;
    }

    String page = "<html><body style='font-family:Arial;background:#0f172a;color:white;text-align:center;'>";

    page += "<h2>Settings</h2>";

    page += "<form id='settingsForm' action='/saveSettings' method='POST'>";

    page += "<h3>Admin Settings</h3>";
    page += "Username:<br><input name='adminUser' value='"+adminUser+"'><br>";
    page += "Password:<br><input name='adminPass' value='"+adminPass+"'><br><br>";

    page += "<h3>WiFi Settings</h3>";
    page += "SSID:<br><input name='sta_ssid' value='"+sta_ssid+"'><br>";
    page += "Password:<br><input name='sta_password' value='"+sta_password+"'><br><br>";

    page += "<h3>Access Point</h3>";
    page += "AP Name:<br><input name='ap_ssid' value='"+ap_ssid+"'><br>";
    page += "AP Password:<br><input name='ap_password' value='"+ap_password+"'><br><br>";

    page += "<button type='submit'>Save</button>";

    page += "<script>";
    page += "window.onload = function(){";
    page += "let submitted = false;";
    page += "document.getElementById('settingsForm').addEventListener('submit', function(e){";
    page += "if(submitted) return;";
    page += "if(!confirm('Save settings and restart ESP32?')){";
    page += "e.preventDefault();";
    page += "return;";
    page += "}";
    page += "submitted = true;";
    page += "window.stop();";
    page += "document.body.innerHTML = '<h2>Saving settings...</h2><p>Restarting...</p>';";
    page += "});";
    page += "};";
    page += "</script>";
    page += "</form>";   // close form FIRST
    page += "<br><br><a href='/'><button type='button'>Back</button></a>";
    page += "</body></html>";

    server.sendHeader("Cache-Control", "no-store, no-cache, must-revalidate");
    server.sendHeader("Pragma", "no-cache");
    server.sendHeader("Expires", "-1");
    server.send(200,"text/html",page);
}
/*------------------------Saved Settings----------------------*/

void saveSettings(String newAdminUser, String newAdminPass,
                  String newSSID, String newSTAPass,
                  String newAPSSID, String newAPPass){

    DynamicJsonDocument doc(512);

    doc["adminUser"] = newAdminUser;
    doc["adminPass"] = newAdminPass;
    doc["sta_ssid"] = newSSID;
    doc["sta_password"] = newSTAPass;
    doc["ap_ssid"] = newAPSSID;
    doc["ap_password"] = newAPPass;

    File f = LittleFS.open("/settings.json", "w");
    if(!f){
        Serial.println("Failed to save settings!");
        return;
    }

    serializeJson(doc, f);
    f.flush();
    f.close();

    delay(200);

    Serial.println("Settings saved sucessfully");
}

/*------------------------Load Settings----------------------*/
void loadSettings(){
    if(!LittleFS.exists("/settings.json")){
        Serial.println("No settings file, using defaults");
        return;
    }

    File f = LittleFS.open("/settings.json", "r");
    DynamicJsonDocument doc(512);

    if(deserializeJson(doc, f)){
        Serial.println("Failed to parse settings, using defaults");
        f.close();
        return;
    }

    adminUser = doc["adminUser"] | adminUser;
    adminPass = doc["adminPass"] | adminPass;
    sta_ssid = doc["sta_ssid"] | sta_ssid;
    sta_password = doc["sta_password"] | sta_password;
    ap_ssid = doc["ap_ssid"] | ap_ssid;
    ap_password = doc["ap_password"] | ap_password;

    f.close();

    Serial.println("=== LOADING SETTINGS ===");

    if(LittleFS.exists("/settings.json")){
        Serial.println("Settings file FOUND");
    } else {
        Serial.println("Settings file NOT FOUND");
    }

    Serial.println("Settings loaded:");
    Serial.println("---- LOADED SETTINGS ----");
    Serial.println("Admin: " + adminUser);
    Serial.println("WiFi SSID: " + sta_ssid);
    Serial.println("WiFi PASS: " + sta_password);
    Serial.println("AP SSID: " + ap_ssid);
    Serial.println("-------------------------");
}

/*------------------------Handling Saving Settings---------------------*/
void handleSaveSettings(){

    String newAdminUser = server.arg("adminUser");
    String newAdminPass = server.arg("adminPass");

    String newSSID = server.arg("sta_ssid");
    String newSTAPass = server.arg("sta_password");

    String newAPSSID = server.arg("ap_ssid");
    String newAPPass = server.arg("ap_password");

    // ✅ VALIDATION
    if(newAdminUser == "" || newAdminPass.length() < 4){
        server.send(200,"text/html","<h2>Invalid admin credentials</h2>");
        return;
    }

    if(newSSID == ""){
        server.send(200,"text/html","<h2>WiFi SSID cannot be empty</h2>");
        return;
    }

    if(newAPPass != "" && newAPPass.length() < 8){
        server.send(200,"text/html","<h2>AP password must be at least 8 characters</h2>");
        return;
    }

    if(newAPSSID == ""){
    server.send(200,"text/html","<h2>AP SSID cannot be empty</h2>");
    return;
    }

    adminUser = newAdminUser;
    if(newAdminPass.length() > 0) adminPass = newAdminPass;

    sta_ssid = newSSID;
    sta_password = newSTAPass;
    if(sta_password == ""){
        Serial.println("⚠ Connecting to OPEN WiFi network");
    }

    ap_ssid = newAPSSID;
    ap_password = newAPPass;

    if(ap_password == ""){
        Serial.println("⚠ Starting OPEN AP");
    }else{
        Serial.println("🔒 Starting SECURED AP");
    }

    saveSettings(newAdminUser, newAdminPass, newSSID, newSTAPass, newAPSSID, newAPPass);

    delay(300);

    Serial.println("NEW SETTINGS RECEIVED:");
    Serial.println("SSID: " + newSSID);
    Serial.println("PASS: " + newSTAPass);

    server.send(200,"text/html",
    "<html><body style='text-align:center;background:#0f172a;color:white;'>"
    "<h2>Settings Saved</h2>"
    "<p>Restarting ESP32...</p>"
    "</body></html>");

    delay(100);  // Increased delay to ensure response is sent
    server.handleClient();
    delay(2000);  // Increased delay for browser to receive response
    shouldRestart = true;
    Serial.println("Restarting ESP32 NOW...");
}

/*------------------------Setup----------------------*/
    void setup(){

    Serial.begin(115200);
    SPI.begin();
    rfid.PCD_Init();
    rfid.PCD_SetAntennaGain(rfid.RxGain_max);
    delay(50);
    rfid.PCD_DumpVersionToSerial();
    delay(100);

    Wire.begin(21,22);
    Wire.setClock(100000);

    hardwareCheck();

    lcdSafePrint("RFID Attendance", "Starting...");
    delay(1500);
    
    if(!LittleFS.begin(false)){
        Serial.println("LittleFS mount failed!");
    } else {
        Serial.println("LittleFS mounted successfully");
    }

    loadSettings();

    WiFi.disconnect(true,true);
    delay(500);
    WiFi.mode(WIFI_OFF);
    delay(500);
    WiFi.mode(WIFI_STA);
    WiFi.setSleep(false);
    WiFi.persistent(false);
    delay(500);

    Serial.println("---- CONNECTING WITH ----");
    Serial.println("SSID: " + sta_ssid);
    Serial.println("PASS: " + sta_password);
    Serial.println("-------------------------");

    if(sta_password == ""){
    WiFi.begin(sta_ssid.c_str()); // open network
    }else{
        WiFi.begin(sta_ssid.c_str(), sta_password.c_str());
    }

    unsigned long startAttempt = millis();
    int dots = 0;

    while (WiFi.status()!=WL_CONNECTED && millis()-startAttempt<10000){
    delay(500);

    if(lcdAvailable){
        String dotStr = "";
        for(int i=0;i<(dots % 4);i++) dotStr += ".";

        lcdSafePrint("Connecting WiFi", dotStr);
    }

    dots++;
    }

    if (WiFi.status()==WL_CONNECTED){
        lcdSafePrint("Connected", WiFi.localIP().toString());
        delay(1500);

        lcdSafePrint(WiFi.localIP().toString());
        delay(2500);
    }else{
        lcdSafePrint("WiFi Failed");
        delay(1500);

        lcdSafePrint("Starting AP");
        delay(1500);

        WiFi.mode(WIFI_AP);
        if(ap_password == ""){
        WiFi.softAP(ap_ssid.c_str()); 
        }else{
        WiFi.softAP(ap_ssid.c_str(), ap_password.c_str());
        }
        WiFi.setSleep(false);

        IPAddress IP = WiFi.softAPIP();

        lcdSafePrint("AP Mode");
        delay(1500);

        lcdSafePrint(IP.toString());
        delay(2500);

        dnsServer.start(53, "*", IP);
    }
    
    if(WiFi.status()==WL_CONNECTED){
    configTime(0,0,"pool.ntp.org");

    unsigned long ntpStart = millis();
    while(time(nullptr)<100000 && millis()-ntpStart < 5000){
            delay(100);
        }
    }

    IPAddress ip;

    if(WiFi.getMode()==WIFI_STA && WiFi.status()==WL_CONNECTED){
        ip = WiFi.localIP();
        lcdSafePrint("WiFi Ready", ip.toString());
    }else{
        ip = WiFi.softAPIP();
        lcdSafePrint("AP Mode Ready", ip.toString());
    }


    File f = LittleFS.open("/attendance.csv", "a+");
    if(f.size() == 0){
        f.println("TYPE,UID,NAME,ENROLL,TIME");
    }
    f.close();
    loadStudents();

    server.on("/",[](){

    if(!isLoggedIn){
    loginPage();
    return;
    }

    server.send(200,"text/html",dashboard());

    });

    server.onNotFound([](){
        Serial.println("⚠ Unknown URL: " + server.uri());
        server.send(404, "text/plain", "Not found");
    });

    server.on("/login",HTTP_POST,handleLogin);
    server.on("/logout",logout);
    server.on("/registerPage",registerPage);
    server.on("/cancelRegistration",cancelRegistration);
    server.on("/delete",deleteStudent);

    server.on("/students",[](){server.send(200,"text/html",studentHTML());});
    server.on("/register", HTTP_POST, registerStudent);
    server.on("/import",HTTP_POST,importCSV);
    server.on("/download",handleDownload);
    server.on("/history",handleHistory);
    server.on("/chart",handleChart);

    server.on("/attendance",attendancePage);
    server.on("/attendanceData",attendanceData);
    server.on("/lastscan", lastScan);
    server.on("/manage", manageStudentsPage);

    server.on("/settings", settingsPage);
    server.on("/saveSettings", HTTP_POST, handleSaveSettings);
    server.on("/chart.js", HTTP_GET, [](){
    File f = LittleFS.open("/chart.js", "r");
    if(!f){
        server.send(404, "text/plain", "chart.js missing");
        return;
    }
    server.streamFile(f, "application/javascript");
    f.close();
    });
    
    server.on("/favicon.ico", HTTP_GET, [](){
    server.send(204); // No content
    });
    server.begin();
    }

    /* -------------------- LOOP -------------------- */

    void loop(){

    if(WiFi.getMode()==WIFI_AP){
        dnsServer.processNextRequest();
    }

    if(registrationLock && millis()-registrationStart>15000){
        registrationLock = false;
        pendingUID = "";

    lcdSafePrint("Timeout Reset", "Lock Released");

    delay(1500);

    if(WiFi.getMode()==WIFI_STA && WiFi.status()==WL_CONNECTED){
        lcdSafePrint("WiFi Ready", WiFi.localIP().toString());
    }else{
        lcdSafePrint("AP Mode Ready", WiFi.softAPIP().toString());
    }

    Serial.println("Registration timeout");
    }  

    server.handleClient();

    if(WiFi.getMode() == WIFI_STA){

    if(WiFi.status() != WL_CONNECTED){

        static unsigned long lastReconnect = 0;

        if(millis() - lastReconnect > 10000){

            Serial.println("Reconnecting WiFi...");

            WiFi.disconnect(true, true);
            delay(100);

            if(sta_password == ""){
                WiFi.begin(sta_ssid.c_str());
            }else{
                WiFi.begin(sta_ssid.c_str(), sta_password.c_str());
            }

            lastReconnect = millis();
        }
    }
}   

    if(shouldRestart){
    Serial.println("Restarting ESP32...");
    
    delay(300);

    server.stop();
    dnsServer.stop();

    WiFi.disconnect(true,true);
    WiFi.mode(WIFI_OFF);
    
    delay(700);

    ESP.restart();
    }   

checkDay();

    scanRFID();
    yield();
}