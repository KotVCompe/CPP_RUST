#pragma once

#ifndef _INC_WINAPIFAMILY
#define _INC_WINAPIFAMILY
#define WINAPI_PARTITION_DESKTOP 0x1
#define WINAPI_PARTITION_APP     0x2    
#define WINAPI_FAMILY_APP WINAPI_PARTITION_APP
#define WINAPI_FAMILY_DESKTOP_APP (WINAPI_PARTITION_DESKTOP | WINAPI_PARTITION_APP)    
#ifndef WINAPI_FAMILY
#define WINAPI_FAMILY WINAPI_FAMILY_DESKTOP_APP
#endif
#define WINAPI_FAMILY_PARTITION(v) ((WINAPI_FAMILY & (v)) == (v))
#define WINAPI_FAMILY_ONE_PARTITION(vset, v) ((WINAPI_FAMILY & (vset)) == (v))
#endif

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include <windows.h>
#include <winsock2.h>
#include <ws2tcpip.h>

#include <string>
#include <sstream>
#include <iostream>

struct HttpRequest {
    std::string method;
    std::string path;
    std::string body;
};

class MiniHttpServer {
public:
    using Handler = void(*)(const HttpRequest&, std::string& status, std::string& contentType, std::string& responseBody);

    MiniHttpServer(int port, Handler handler) : port_(port), handler_(handler) {}

    void run() {
        WSADATA wsaData;
        if (WSAStartup(MAKEWORD(2, 2), &wsaData) != 0) {
            std::cerr << "WSAStartup failed\n";
            return;
        }

        SOCKET serverSocket = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        if (serverSocket == INVALID_SOCKET) {
            std::cerr << "socket creation failed\n";
            WSACleanup();
            return;
        }

        BOOL opt = TRUE;
        setsockopt(serverSocket, SOL_SOCKET, SO_REUSEADDR, (const char*)&opt, sizeof(opt));

        sockaddr_in serverAddr{};
        serverAddr.sin_family = AF_INET;
        serverAddr.sin_addr.s_addr = INADDR_ANY;
        serverAddr.sin_port = htons(port_);

        if (bind(serverSocket, (sockaddr*)&serverAddr, sizeof(serverAddr)) == SOCKET_ERROR) {
            std::cerr << "bind failed on port " << port_ << "\n";
            closesocket(serverSocket);
            WSACleanup();
            return;
        }

        if (listen(serverSocket, SOMAXCONN) == SOCKET_ERROR) {
            std::cerr << "listen failed\n";
            closesocket(serverSocket);
            WSACleanup();
            return;
        }

        std::cout << "[C++ Engine] HTTP Server started at http://localhost:" << port_ << std::endl;

        while (true) {
            SOCKET clientSocket = accept(serverSocket, nullptr, nullptr);
            if (clientSocket == INVALID_SOCKET) {
                break;
            }

            char buffer[65536];
            int bytesReceived = recv(clientSocket, buffer, sizeof(buffer) - 1, 0);
            if (bytesReceived > 0) {
                buffer[bytesReceived] = '\0';
                std::string raw(buffer, bytesReceived);

                HttpRequest req;
                size_t firstSpace = raw.find(' ');
                if (firstSpace != std::string::npos) {
                    req.method = raw.substr(0, firstSpace);
                    size_t secondSpace = raw.find(' ', firstSpace + 1);
                    if (secondSpace != std::string::npos) {
                        req.path = raw.substr(firstSpace + 1, secondSpace - (firstSpace + 1));
                    }
                }

                size_t headerEnd = raw.find("\r\n\r\n");
                if (headerEnd != std::string::npos) {
                    req.body = raw.substr(headerEnd + 4);
                }

                std::string status = "200 OK";
                std::string contentType = "application/json";
                std::string resBody;

                if (req.method == "OPTIONS") {
                    std::ostringstream ss;
                    ss << "HTTP/1.1 204 No Content\r\n"
                       << "Access-Control-Allow-Origin: *\r\n"
                       << "Access-Control-Allow-Methods: GET, POST, OPTIONS\r\n"
                       << "Access-Control-Allow-Headers: Content-Type\r\n"
                       << "Content-Length: 0\r\n\r\n";
                    std::string res = ss.str();
                    send(clientSocket, res.c_str(), (int)res.size(), 0);
                    closesocket(clientSocket);
                    continue;
                }

                handler_(req, status, contentType, resBody);

                std::ostringstream ss;
                ss << "HTTP/1.1 " << status << "\r\n"
                   << "Content-Type: " << contentType << "; charset=utf-8\r\n"
                   << "Access-Control-Allow-Origin: *\r\n"
                   << "Access-Control-Allow-Methods: GET, POST, OPTIONS\r\n"
                   << "Access-Control-Allow-Headers: Content-Type\r\n"
                   << "Content-Length: " << resBody.size() << "\r\n"
                   << "Connection: close\r\n\r\n"
                   << resBody;

                std::string response = ss.str();
                send(clientSocket, response.c_str(), (int)response.size(), 0);
            }
            closesocket(clientSocket);
        }

        closesocket(serverSocket);
        WSACleanup();
    }

private:
    int port_;
    Handler handler_;
};
