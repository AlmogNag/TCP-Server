#define _WINSOCK_DEPRECATED_NO_WARNINGS
#define _CRT_SECURE_NO_WARNINGS

#pragma comment(lib, "Ws2_32.lib")
#include <iostream>
#include <ws2tcpip.h>
#include <string>
#include <cstring>
#include <map>
#include <unordered_map>
#include <sstream>
#include <fstream>
#include <direct.h>
#include <sys/stat.h>
#include <errno.h>

using namespace std;

// ================== constant and general definition ==================
const int TIME_PORT = 27015;
const int MAX_SOCKETS = 60;
const int EMPTY = 0;
const int LISTEN = 1;
const int RECEIVE = 2;
const int IDLE = 3;
const int SEND = 4;

static const string ROOT_DIRECTORY = "./wwwroot";
static const string DEFAULT_RESOURCE = "index.html"; // default index

// Enum for type methods 
enum METHOD
{
    GET,
    POST,
    PUT,
    DELET,
    HEAD,
    OPTIONS,
    TRACE,
    NOT_VALID
};

// Enum for supported languages
enum LANGUAGE {
    en,
    he,
    fr
};

//Enum for file type 
enum fileType {
    TEXT_HTML,
    TEXT_PLAIN,
    APPLICATION_JSON,
    IMAGE_JPEG,
    IMAGE_PNG,
    IMAGE_GIF,
    NOT_SUPPORTED
};

static inline string trim(const string& str)
{
    size_t start = str.find_first_not_of(" \t\r\n");
    size_t end = str.find_last_not_of(" \t\r\n");
    return (start == string::npos || end == string::npos) ? "" : str.substr(start, end - start + 1);
}

struct SocketState
{
    SOCKET id;                  // socket handle 
    int recv;                   // EMPTY / LISTEN / RECEIVE
    int send;                   //  IDLE / SEND
    int sendSubType;            // type of request 
    char buffer[4096];          // temp buffer for latest recv chunk
    int len;                    // size used in buffer 

    map<string, string> headers;
    time_t lastActivity;       

    string inbuf;            
    string outbuf;             
    size_t sendOffset;         
};

// ================== Function declaration ==================
bool addSocket(SocketState* sockets, int& socketsCount, SOCKET id, int what);
void removeSocket(SocketState* sockets, int& socketsCount, int index);
void acceptConnection(SocketState* sockets, int& socketsCount, int index);
void receiveMessage(SocketState* sockets, int& socketsCount, int index);
void queueResponse(SocketState* sockets, int index, const string& payload, bool closeAfterSend);
void sendResponse(SocketState* sockets, int& socketsCount, int index);
void dispatchIfComplete(SocketState* sockets, int index);

void processRequest(SocketState* sockets, int index, METHOD methodType, const string& fullRequest);

// Processing the request line and the query
string getResourceAndQuery(const string& buffer, string& queryString);
void parse_query_string(const string& queryString, unordered_map<string, string>& query_parameters);
static inline LANGUAGE getLangEnum(const unordered_map<string, string>& qp);
static inline string langToCode(LANGUAGE lang);
static inline string resolvePathWithLang(const string& resourcePath, LANGUAGE lang);
static inline bool badPath(const string& p);

// Building HTTP responses
void makeHeader(string& sendMsg, const string& status, const string& contentType);
void makeBody(string& response, const string& body);

// Content and file types
string getContentTypeString(fileType type);
bool isBinaryData(fileType dataType);
string read_file(ifstream& file);

// Method handlers
void optionsRequest(string& sendMsg);
void GetMethodHandler(string& response, const string& requestBuffer, bool HEAD = false);
void PostMethodHandler(SocketState* sockets, string& sendMsg, const string& buffer);
void PutMethodHandler(string& sendMsg, const string& buffer);
void DeleteMethodHandler(string& sendMsg, const string& requestBuffer);
void TraceMethodHandler(string& sendMsg, const string& fullRequest);
void NotAllowMethodHandler(string& response);

int main()
{
    cout << "Wait for clients' requests on port 27015." << std::endl;
    SocketState sockets[MAX_SOCKETS] = { 0 };
    int socketsCount = 0;

    // Initialize Winsock
    WSAData wsaData;
    if (NO_ERROR != WSAStartup(MAKEWORD(2, 2), &wsaData))
    {
        cout << "HTTP Server: Error at WSAStartup()\n";
        return 0;
    }

    // Create a listening socket
    SOCKET listenSocket = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (INVALID_SOCKET == listenSocket)
    {
        cout << "HTTP Server: Error at socket(): " << WSAGetLastError() << endl;
        WSACleanup();
        return 0;
    }

    // Non-blocking also for listen socket (to avoid any blocking ops)
    unsigned long nb = 1;
    if (ioctlsocket(listenSocket, FIONBIO, &nb) != 0)
    {
        cout << "HTTP Server: Error at ioctlsocket(listen): " << WSAGetLastError() << endl;
    }

    sockaddr_in serverService;
    serverService.sin_family = AF_INET;
    serverService.sin_addr.s_addr = INADDR_ANY;
    serverService.sin_port = htons(TIME_PORT);

    if (SOCKET_ERROR == bind(listenSocket, (SOCKADDR*)&serverService, sizeof(serverService)))
    {
        cout << "HTTP Server: Error at bind(): " << WSAGetLastError() << endl;
        closesocket(listenSocket);
        WSACleanup();
        return 0;
    }

    if (SOCKET_ERROR == listen(listenSocket, 5))
    {
        cout << "HTTP Server: Error at listen(): " << WSAGetLastError() << endl;
        closesocket(listenSocket);
        WSACleanup();
        return 0;
    }

    addSocket(sockets, socketsCount, listenSocket, LISTEN);

    while (true)
    {
        fd_set waitRecv;
        FD_ZERO(&waitRecv);
        for (int i = 0; i < MAX_SOCKETS; i++)
        {
            if ((sockets[i].recv == LISTEN) || (sockets[i].recv == RECEIVE))
                FD_SET(sockets[i].id, &waitRecv);
        }

        fd_set waitSend;
        FD_ZERO(&waitSend);
        for (int i = 0; i < MAX_SOCKETS; i++)
        {
            if (sockets[i].send == SEND)
                FD_SET(sockets[i].id, &waitSend);
        }

        timeval tv; tv.tv_sec = 0; tv.tv_usec = 200000;
        int nfd = select(0, &waitRecv, &waitSend, NULL, &tv);
        if (nfd == SOCKET_ERROR)
        {
            cout << "HTTP Server: Error at select(): " << WSAGetLastError() << endl;
            WSACleanup();
            return 0;
        }

        for (int i = 0; i < MAX_SOCKETS && nfd > 0; i++)
        {
            if (FD_ISSET(sockets[i].id, &waitRecv))
            {
                nfd--;
                switch (sockets[i].recv)
                {
                case LISTEN:
                    acceptConnection(sockets, socketsCount, i);
                    break;
                case RECEIVE:
                    receiveMessage(sockets, socketsCount, i);
                    break;
                }
            }
        }

        for (int i = 0; i < MAX_SOCKETS && nfd > 0; i++)
        {
            if (FD_ISSET(sockets[i].id, &waitSend))
            {
                nfd--;
                if (sockets[i].send == SEND)
                    sendResponse(sockets, socketsCount, i);
            }
        }

        time_t now = time(NULL);
        for (int i = 0; i < MAX_SOCKETS; i++)
        {
            if (sockets[i].recv != EMPTY && sockets[i].recv != LISTEN && sockets[i].id != 0)
            {
                if (difftime(now, sockets[i].lastActivity) > 120.0)
                {
                    closesocket(sockets[i].id);
                    removeSocket(sockets, socketsCount, i);
                }
            }
        }
    }

    cout << "HTTP Server: Closing Connection.\n";
    closesocket(listenSocket);
    WSACleanup();
    return 0;
}

bool addSocket(SocketState* sockets, int& socketsCount, SOCKET id, int what)
{
    for (int i = 0; i < MAX_SOCKETS; i++)
    {
        if (sockets[i].recv == EMPTY)
        {
            sockets[i].id = id;
            sockets[i].recv = what;
            sockets[i].send = IDLE;
            sockets[i].sendSubType = 0;
            sockets[i].len = 0;
            sockets[i].lastActivity = time(NULL);
            sockets[i].inbuf.clear();
            sockets[i].outbuf.clear();
            sockets[i].sendOffset = 0;
            socketsCount++;
            return true;
        }
    }
    return false;
}

void removeSocket(SocketState* sockets, int& socketsCount, int index)
{
    sockets[index].recv = EMPTY;
    sockets[index].send = EMPTY;
    sockets[index].id = 0;
    sockets[index].inbuf.clear();
    sockets[index].outbuf.clear();
    sockets[index].sendOffset = 0;
    socketsCount--;
}

void acceptConnection(SocketState* sockets, int& socketsCount, int index)
{
    SOCKET id = sockets[index].id;
    struct sockaddr_in from;
    int fromLen = sizeof(from);

    SOCKET msgSocket = accept(id, (struct sockaddr*)&from, &fromLen);
    if (INVALID_SOCKET == msgSocket)
    {
        cout << "HTTP Server: Error at accept(): " << WSAGetLastError() << endl;
        return;
    }
    cout << "HTTP Server: Client " << inet_ntoa(from.sin_addr) << ":" << ntohs(from.sin_port) << " connected." << endl;

    unsigned long flag = 1;
    if (ioctlsocket(msgSocket, FIONBIO, &flag) != 0)
    {
        cout << "HTTP Server: Error at ioctlsocket(msg): " << WSAGetLastError() << endl;
    }

    if (!addSocket(sockets, socketsCount, msgSocket, RECEIVE))
    {
        cout << "\t\tToo many connections, dropped!\n";
        closesocket(msgSocket);
    }
}

// Helper: detect end of headers ("\r\n\r\n")
static inline int findHeadersEnd(const string& s)
{
    for (size_t i = 0; i + 3 < s.size(); ++i)
    {
        if (s[i] == '\r' && s[i + 1] == '\n' && s[i + 2] == '\r' && s[i + 3] == '\n')
            return int(i + 4);
    }
    return -1;
}

// Parse method token at the beginning of request line
static inline METHOD parseMethod(const string& s)
{
    if (s.rfind("GET ", 0) == 0) return GET;
    if (s.rfind("HEAD ", 0) == 0) return HEAD;
    if (s.rfind("POST ", 0) == 0) return POST;
    if (s.rfind("PUT ", 0) == 0) return PUT;
    if (s.rfind("DELETE ", 0) == 0) return DELET;
    if (s.rfind("OPTIONS ", 0) == 0) return OPTIONS;
    if (s.rfind("TRACE ", 0) == 0) return TRACE;
    return NOT_VALID;
}

void receiveMessage(SocketState* sockets, int& socketsCount, int index)
{
    SOCKET msgSocket = sockets[index].id;

    int bytesRecv = recv(msgSocket, sockets[index].buffer, sizeof(sockets[index].buffer), 0);

    if (bytesRecv == SOCKET_ERROR)
    {
        int e = WSAGetLastError();
        if (e == WSAEWOULDBLOCK)
            return; // nothing to read now
        cout << "HTTP Server: Error at recv(): " << e << endl;
        closesocket(msgSocket);
        removeSocket(sockets, socketsCount, index);
        return;
    }

    if (bytesRecv == 0)
    {
        closesocket(msgSocket);
        removeSocket(sockets, socketsCount, index);
        return;
    }

    // Update activity on any received bytes ("since the last byte arrived")
    sockets[index].lastActivity = time(NULL);

    // Append into inbuf
    sockets[index].inbuf.append(sockets[index].buffer, sockets[index].buffer + bytesRecv);


    // Try dispatch if we have a complete request (headers [+ body])
    dispatchIfComplete(sockets, index);
}

void dispatchIfComplete(SocketState* sockets, int index)
{
    // We only handle one request at a time per connection in this assignment
    // If already preparing/sending a response, do nothing
    if (sockets[index].send == SEND) return;

    const string& s = sockets[index].inbuf;
    if (s.empty()) return;

    int headersEnd = findHeadersEnd(s);
    if (headersEnd < 0) return; // headers not complete yet

    // Find content-length (if any)
    int contentLen = 0;
    {
        string headers = s.substr(0, headersEnd);
        // case-insensitive naive scan for Content-Length
        string lower = headers;
        for (size_t i = 0; i < lower.size(); ++i) lower[i] = (char)tolower(lower[i]);
        size_t p = lower.find("content-length:");
        if (p != string::npos)
        {
            size_t nl = headers.find('\n', p);
            string v = headers.substr(p + 15, (nl == string::npos ? headers.size() : nl) - (p + 15));
            contentLen = atoi(trim(v).c_str());
        }
    }

    // Total bytes required for a full request
    size_t totalNeeded = (size_t)headersEnd + (size_t)contentLen;
    if (s.size() < totalNeeded) return; // body not complete yet

    // We have a full request in [0..totalNeeded)
    string fullRequest = s.substr(0, totalNeeded);

    METHOD m = parseMethod(fullRequest);
    processRequest(sockets, index, m, fullRequest);

    // Remove consumed request bytes from inbuf (no pipelining assumed)
    sockets[index].inbuf.erase(0, totalNeeded);
}

void queueResponse(SocketState* sockets, int index, const string& payload, bool closeAfterSend)
{
    sockets[index].outbuf = payload;
    sockets[index].sendOffset = 0;
    sockets[index].send = SEND;
    // We will close for explicit 405 case inside sendResponse when requested
    if (closeAfterSend)
        sockets[index].sendSubType = NOT_VALID; // mark to close after send
}

void sendResponse(SocketState* sockets, int& socketsCount, int index)
{
    SOCKET msgSocket = sockets[index].id;

    if (sockets[index].sendOffset >= sockets[index].outbuf.size())
    {
        // nothing to send
        sockets[index].send = IDLE;
        sockets[index].outbuf.clear();
        sockets[index].sendOffset = 0;
        return;
    }

    int toSend = (int)(sockets[index].outbuf.size() - sockets[index].sendOffset);
    int bytesSent = send(msgSocket, sockets[index].outbuf.data() + sockets[index].sendOffset, toSend, 0);

    if (bytesSent == SOCKET_ERROR)
    {
        int e = WSAGetLastError();
        if (e == WSAEWOULDBLOCK)
            return; // try again later
        cout << "HTTP Server: Error at send(): " << e << endl;
        closesocket(msgSocket);
        removeSocket(sockets, socketsCount, index);
        return;
    }

    sockets[index].sendOffset += (size_t)bytesSent;
    sockets[index].lastActivity = time(NULL);

    if (sockets[index].sendOffset == sockets[index].outbuf.size())
    {
        // Done sending this response
        cout << "HTTP Server: Sent " << bytesSent << "/" << sockets[index].outbuf.size() << " bytes.\n";
        bool mustClose = (sockets[index].sendSubType == NOT_VALID);

        sockets[index].send = IDLE;
        sockets[index].outbuf.clear();
        sockets[index].sendOffset = 0;

        if (mustClose)
        {
            closesocket(msgSocket);
            removeSocket(sockets, socketsCount, index);
        }
    }
}

void processRequest(SocketState* sockets, int index, METHOD methodType, const string& fullRequest)
{
    string sendMsg;
    bool closeAfterSend = false;

    switch (methodType)
    {
    case OPTIONS:
        optionsRequest(sendMsg);
        break;
    case GET:
        GetMethodHandler(sendMsg, fullRequest, false);
        break;
    case HEAD:
        GetMethodHandler(sendMsg, fullRequest, true);
        break;
    case POST:
        PostMethodHandler(sockets, sendMsg, fullRequest);
        break;
    case PUT:
        PutMethodHandler(sendMsg, fullRequest);
        break;
    case DELET:
        DeleteMethodHandler(sendMsg, fullRequest);
        break;
    case TRACE:
        TraceMethodHandler(sendMsg, fullRequest); // echo exactly what was received
        break;
    case NOT_VALID:
        NotAllowMethodHandler(sendMsg);
        closeAfterSend = true; // close per spec in your original code path
        break;
    default: break;
    }

    queueResponse(sockets, index, sendMsg, closeAfterSend);
}

// ================== Helpers ==================

// Extracts resource and query string from a request
string getResourceAndQuery(const string& buffer, string& queryString) {
    size_t startPos = buffer.find(" ");
    size_t endPos = buffer.find(" ", startPos + 1);
    string resource = buffer.substr(startPos + 1, endPos - startPos - 1);
    size_t queryPos = resource.find("?");
    if (queryPos != string::npos) {
        queryString = resource.substr(queryPos + 1);
        resource = resource.substr(0, queryPos);
    }
    return resource;
}

void parse_query_string(const string& queryString, unordered_map<string, string>& query_parameters) {
    size_t pos = 0, end;
    while ((end = queryString.find("&", pos)) != string::npos) {
        string pair = queryString.substr(pos, end - pos);
        size_t eqPos = pair.find("=");
        if (eqPos != string::npos) {
            query_parameters[pair.substr(0, eqPos)] = pair.substr(eqPos + 1);
        }
        pos = end + 1;
    }
    if (pos < queryString.length()) {
        string pair = queryString.substr(pos);
        size_t eqPos = pair.find("=");
        if (eqPos != string::npos) {
            query_parameters[pair.substr(0, eqPos)] = pair.substr(eqPos + 1);
        }
    }
}

static inline string langToCode(LANGUAGE lang) {
    switch (lang) {
    case he: return "he";
    case fr: return "fr";
    default: return "en";
    }
}

static inline LANGUAGE getLangEnum(const unordered_map<string, string>& qp) {
    auto it = qp.find("lang");
    if (it == qp.end()) return en;
    if (it->second == "he") return he;
    if (it->second == "fr") return fr;
    return en;
}

static inline string resolvePathWithLang(const string& resourcePath, LANGUAGE lang) {
    string p = resourcePath;
    if (p == "/" || p.empty()) p = "/index_en.html";
    size_t dot = p.find_last_of('.');
    if (dot == string::npos) {
        p += ".html";
        dot = p.find_last_of('.');
    }
    string code = langToCode(lang);
    return p.substr(0, dot) + "_" + code + p.substr(dot);
}

static inline bool badPath(const string& p)
{
    return (p.find("..") != string::npos);
}

// ================== Response builders ==================

string getContentTypeString(fileType type) {
    switch (type) {
    case fileType::TEXT_HTML: return "text/html";
    case fileType::TEXT_PLAIN: return "text/plain";
    case fileType::APPLICATION_JSON: return "application/json";
    case fileType::IMAGE_JPEG: return "image/jpeg";
    case fileType::IMAGE_PNG: return "image/png";
    case fileType::IMAGE_GIF: return "image/gif";
    case fileType::NOT_SUPPORTED: return "application/octet-stream";
    default: return "application/octet-stream";
    }
}

bool isBinaryData(fileType dataType) {
    return (dataType == IMAGE_JPEG || dataType == IMAGE_PNG || dataType == APPLICATION_JSON);
}

string read_file(ifstream& file) {
    stringstream buffer;
    buffer << file.rdbuf();
    return buffer.str();
}

void makeHeader(string& sendMsg, const string& status, const string& contentType) {
    sendMsg = "HTTP/1.1 " + status + "\r\n";
    sendMsg += "Content-Type: " + contentType + "\r\n";
    sendMsg += "Server: HTTP Web Server\r\n";
}

void makeBody(string& sendMsg, const string& body) {
    sendMsg += "Content-Length: " + to_string(body.length()) + "\r\n\r\n";
    sendMsg += body;
}

// ================== Method Handlers ==================

// Handles an OPTIONS request
void optionsRequest(string& sendMsg) {
    makeHeader(sendMsg, "204 No Content", "text/plain");
    sendMsg += "Allow: OPTIONS, GET, HEAD, POST, PUT, DELETE, TRACE\r\n";
    sendMsg += "Content-Length: 0\r\n\r\n";
}

// Handles HTTP GET and HEAD requests
void GetMethodHandler(string& sendMsg, const string& requestBuffer, bool HEAD)
{
    unordered_map<string, string> qp;
    string queryString;
    string resourcePath = getResourceAndQuery(requestBuffer, queryString);
    if (resourcePath == "/")
        resourcePath = "/index.html";

    if (badPath(resourcePath)) {
        makeHeader(sendMsg, "400 Bad Request", "text/plain");
        makeBody(sendMsg, "Invalid path");
        return;
    }

    if (!queryString.empty()) parse_query_string(queryString, qp);

    LANGUAGE lang = getLangEnum(qp);
    string rel = resolvePathWithLang(resourcePath, lang);     // /index_he.html
    string full = ROOT_DIRECTORY + rel;                        // ./wwwroot/index_he.html
    string contentType = "text/html";

    ifstream f(full, ios::binary);
    if (!f.is_open()) {
        // fallback: maybe there is a file exactly at the original path
        f.open(ROOT_DIRECTORY + resourcePath, ios::binary);
        if (!f.is_open()) {
            makeHeader(sendMsg, "404 Not Found", "text/html");
            makeBody(sendMsg, "<html><body><h1>404 Not Found</h1><p>File not found.</p></body></html>");
            return;
        }
    }

    std::ostringstream oss; oss << f.rdbuf();
    string body = oss.str();

    if (HEAD) {
        makeHeader(sendMsg, "200 OK", contentType);
        sendMsg += "Content-Length: " + to_string(body.size()) + "\r\n\r\n";
    }
    else {
        makeHeader(sendMsg, "200 OK", contentType);
        makeBody(sendMsg, body);
    }
}

// Handles a POST request
void PostMethodHandler(SocketState* sockets, string& sendMsg, const string& buffer) {
    size_t bodyStart = buffer.find("\r\n\r\n");
    if (bodyStart == string::npos) {
        makeHeader(sendMsg, "400 Bad Request", "text/plain");
        makeBody(sendMsg, "Could not find request body");
        return;
    }

    // Extract the body
    string body = buffer.substr(bodyStart + 4);
    cout << "Received POST data: " << body << endl; // per assignment: print string body to console

    string queryString;
    string resource = getResourceAndQuery(buffer, queryString);
    if (badPath(resource)) {
        makeHeader(sendMsg, "400 Bad Request", "text/plain");
        makeBody(sendMsg, "Invalid path");
        return;
    }

    unordered_map<string, string> queryParams;
    parse_query_string(queryString, queryParams);

    LANGUAGE lang = en;
    auto langIt = queryParams.find("lang");
    if (langIt != queryParams.end()) {
        if (langIt->second == "fr") lang = fr;
        else if (langIt->second == "he") lang = he;
    }

    string rel = resolvePathWithLang(resource, lang);
    string filePath = ROOT_DIRECTORY + rel;

    struct stat fileInfo;
    if (stat(filePath.c_str(), &fileInfo) == 0) {
        makeHeader(sendMsg, "409 Conflict", "text/plain");
        makeBody(sendMsg, "Resource already exists");
        return;
    }

    string dirPath = filePath.substr(0, filePath.find_last_of("/\\"));
    if (!dirPath.empty()) {
        if (_mkdir(dirPath.c_str()) != 0 && errno != EEXIST) {
            makeHeader(sendMsg, "500 Internal Server Error", "text/plain");
            makeBody(sendMsg, "Failed to create directory");
            return;
        }
    }

    bool isBinary = (filePath.size() >= 4 && filePath.substr(filePath.size() - 4) == ".bin");
    ofstream outFile;
    if (isBinary) outFile.open(filePath, ios::binary);
    else outFile.open(filePath);

    if (outFile.is_open()) {
        outFile.write(body.c_str(), (std::streamsize)body.length());
        outFile.close();
        makeHeader(sendMsg, "201 Created", "text/plain");
        makeBody(sendMsg, "Resource created successfully");
    }
    else {
        makeHeader(sendMsg, "500 Internal Server Error", "text/plain");
        makeBody(sendMsg, "Failed to create resource");
    }
}

// Handles a PUT request
void PutMethodHandler(string& sendMsg, const string& buffer)
{
    size_t bodyStart = buffer.find("\r\n\r\n");
    if (bodyStart == string::npos) {
        makeHeader(sendMsg, "400 Bad Request", "text/plain");
        makeBody(sendMsg, "Could not find request body");
        return;
    }

    string body = buffer.substr(bodyStart + 4);
    cout << "Received PUT data: " << body << endl;

    string queryString;
    string resourcePath = getResourceAndQuery(buffer, queryString);
    if (resourcePath == "/")
        resourcePath = "/file.txt";

    if (badPath(resourcePath)) {
        makeHeader(sendMsg, "400 Bad Request", "text/plain");
        makeBody(sendMsg, "Invalid path");
        return;
    }

    unordered_map<string, string> queryParams;
    parse_query_string(queryString, queryParams);


    //string rel = resolvePathWithLang(resourcePath, lang);
    string filePath = ROOT_DIRECTORY + resourcePath;

    ofstream outFile;
    
    outFile.open(filePath, ios::app);

    if (outFile.is_open()) {
        outFile.write(body.c_str(), (std::streamsize)body.length());
        outFile.close();
        makeHeader(sendMsg, "200 OK", "text/plain");
        makeBody(sendMsg, "Resource updated successfully");
    }
    else {
        makeHeader(sendMsg, "500 Internal Server Error", "text/plain");
        makeBody(sendMsg, "Failed to update resource");
    }
}

// Handles a DELETE request
void DeleteMethodHandler(string& sendMsg, const string& buffer) {
    string queryString;
    string resourcePath = getResourceAndQuery(buffer, queryString);
    if (resourcePath == "/")
        resourcePath = "/file.txt";

    if (badPath(resourcePath)) {
        makeHeader(sendMsg, "400 Bad Request", "text/plain");
        makeBody(sendMsg, "Invalid path");
        return;
    }

    unordered_map<string, string> qp;
    if (!queryString.empty()) parse_query_string(queryString, qp);

    string filePath = ROOT_DIRECTORY + resourcePath;

    struct stat st;
    if (stat(filePath.c_str(), &st) != 0) {
        makeHeader(sendMsg, "404 Not Found", "text/plain");
        makeBody(sendMsg, "Resource does not exist");
        return;
    }

    if (remove(filePath.c_str()) != 0) {
        makeHeader(sendMsg, "500 Internal Server Error", "text/plain");
        makeBody(sendMsg, "Failed to delete resource");
        return;
    }

    makeHeader(sendMsg, "200 OK", "text/plain");
    makeBody(sendMsg, "Resource deleted successfully");
}

// Handles unsupported HTTP methods
void NotAllowMethodHandler(string& response)
{
    string contentType("text/html");
    string status("405 Method Not Allowed");

    makeHeader(response, status, contentType);
    response += "Allow: OPTIONS, GET, HEAD, POST, PUT, DELETE, TRACE\r\n";
    response += "Content-Length: 0\r\n";
    response += "Connection: close\r\n\r\n";
}

// TRACE must echo the request exactly as received
void TraceMethodHandler(string& response, const string& fullRequest)
{
    string status("200 OK");
    string contentType("message/http");

    makeHeader(response, status, contentType);
    makeBody(response, fullRequest);
}