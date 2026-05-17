#include "ChapaPayment.h"
#include <windows.h>
#include <wininet.h>
#include <fstream>
#include <sstream>
#include <cstdlib>
#include <ctime>

using namespace std;

static string numberToString(long long value) {
    ostringstream os;
    os << value;
    return os.str();
}

string ChapaPayment::trim(const string& value) {
    int start = 0;
    int end = (int)value.size() - 1;

    while (start <= end && (value[start] == ' ' || value[start] == '\t' || value[start] == '\r' || value[start] == '\n')) start++;
    while (end >= start && (value[end] == ' ' || value[end] == '\t' || value[end] == '\r' || value[end] == '\n')) end--;

    if (start > end) return "";
    return value.substr(start, end - start + 1);
}

bool ChapaPayment::readSecretKey(string& secretKey) {
    secretKey = "";

    const char* envKey = getenv("CHAPA_SECRET_KEY");
    if (envKey) {
        secretKey = trim(string(envKey));
        if (!secretKey.empty()) return true;
    }

    string files[4];
    int fileCount = 0;
    files[fileCount++] = "chapa_secret_key.txt";
    files[fileCount++] = "chapa_key.txt";

    char exePath[MAX_PATH];
    DWORD len = GetModuleFileNameA(NULL, exePath, MAX_PATH);
    if (len > 0 && len < MAX_PATH) {
        string basePath(exePath);
        int slash = (int)basePath.find_last_of("\\/");
        if (slash >= 0) {
            string exeDir = basePath.substr(0, slash + 1);
            files[fileCount++] = exeDir + "chapa_secret_key.txt";
            files[fileCount++] = exeDir + "chapa_key.txt";
        }
    }

    for (int i = 0; i < fileCount; i++) {
        ifstream in(files[i].c_str());
        if (!in.is_open()) continue;

        string line;
        while (getline(in, line)) {
            line = trim(line);
            if (line.empty()) continue;
            if (line.find("CHAPA_SECRET_KEY=") == 0) {
                line = trim(line.substr(17));
            }
            secretKey = line;
            in.close();
            return !secretKey.empty();
        }
        in.close();
    }

    return false;
}

string ChapaPayment::escapeJson(const string& value) {
    string out;
    for (int i = 0; i < (int)value.size(); i++) {
        char ch = value[i];
        if (ch == '"') out += "\\\"";
        else if (ch == '\\') out += "\\\\";
        else if (ch == '\n') out += "\\n";
        else if (ch == '\r') out += "\\r";
        else if (ch == '\t') out += "\\t";
        else out += ch;
    }
    return out;
}

string ChapaPayment::buildPayload(double amount, const string& buyerUsername, int listingId, string& txRef) {
    string cleanUser = buyerUsername.empty() ? "buyer" : buyerUsername;
    txRef = "broker-" + cleanUser + "-" + numberToString((long long)listingId) + "-" + numberToString((long long)time(NULL)) + "-" + numberToString((long long)GetTickCount());

    int amountInt = (int)amount;
    if (amountInt <= 0) amountInt = 1;

    string email = cleanUser + "@example.com";

    ostringstream payload;
    payload << "{";
    payload << "\"amount\":\"" << amountInt << "\",";
    payload << "\"currency\":\"ETB\",";
    payload << "\"email\":\"" << escapeJson(email) << "\",";
    payload << "\"first_name\":\"" << escapeJson(cleanUser) << "\",";
    payload << "\"last_name\":\"Broker\",";
    payload << "\"tx_ref\":\"" << escapeJson(txRef) << "\",";
    payload << "\"return_url\":\"https://developer.chapa.co/integrations/accept-payments\",";
    payload << "\"callback_url\":\"https://developer.chapa.co/integrations/accept-payments\",";
    payload << "\"customization\":{";
    payload << "\"title\":\"Broker System Payment\",";
    payload << "\"description\":\"Payment for broker listing ID " << listingId << "\"";
    payload << "},";
    payload << "\"meta\":{";
    payload << "\"payment_reason\":\"Payment for broker listing ID " << listingId << "\",";
    payload << "\"hide_receipt\":false";
    payload << "}";
    payload << "}";

    return payload.str();
}

bool ChapaPayment::postInitialize(const string& secretKey,
                                  const string& payload,
                                  string& response,
                                  string& message) {
    response = "";
    message = "";

    HINTERNET hInternet = InternetOpenA("BrokerSystem-Chapa/1.0", INTERNET_OPEN_TYPE_PRECONFIG, NULL, NULL, 0);
    if (!hInternet) {
        message = "Unable to initialize internet connection for Chapa.";
        return false;
    }

    HINTERNET hConnect = InternetConnectA(hInternet, "api.chapa.co", INTERNET_DEFAULT_HTTPS_PORT, NULL, NULL, INTERNET_SERVICE_HTTP, 0, 0);
    if (!hConnect) {
        InternetCloseHandle(hInternet);
        message = "Unable to connect to api.chapa.co.";
        return false;
    }

    const char* acceptTypes[] = { "application/json", NULL };
    HINTERNET hRequest = HttpOpenRequestA(hConnect,
                                          "POST",
                                          "/v1/transaction/initialize",
                                          NULL,
                                          NULL,
                                          acceptTypes,
                                          INTERNET_FLAG_SECURE | INTERNET_FLAG_RELOAD | INTERNET_FLAG_NO_CACHE_WRITE,
                                          0);
    if (!hRequest) {
        InternetCloseHandle(hConnect);
        InternetCloseHandle(hInternet);
        message = "Unable to create Chapa HTTP request.";
        return false;
    }

    string headers = "Authorization: Bearer " + secretKey + "\r\n";
    headers += "Content-Type: application/json\r\n";
    headers += "Accept: application/json\r\n";

    BOOL sent = HttpSendRequestA(hRequest,
                                 headers.c_str(),
                                 (DWORD)headers.size(),
                                 (LPVOID)payload.c_str(),
                                 (DWORD)payload.size());
    if (!sent) {
        InternetCloseHandle(hRequest);
        InternetCloseHandle(hConnect);
        InternetCloseHandle(hInternet);
        message = "Chapa request failed. Check your internet connection and secret key.";
        return false;
    }

    char buffer[2048];
    DWORD bytesRead = 0;
    while (InternetReadFile(hRequest, buffer, sizeof(buffer) - 1, &bytesRead) && bytesRead > 0) {
        buffer[bytesRead] = '\0';
        response += buffer;
    }

    DWORD statusCode = 0;
    DWORD statusCodeSize = sizeof(statusCode);
    HttpQueryInfoA(hRequest, HTTP_QUERY_STATUS_CODE | HTTP_QUERY_FLAG_NUMBER, &statusCode, &statusCodeSize, NULL);

    InternetCloseHandle(hRequest);
    InternetCloseHandle(hConnect);
    InternetCloseHandle(hInternet);

    if (statusCode < 200 || statusCode >= 300) {
        message = "Chapa returned an error. HTTP status: " + numberToString((long long)statusCode) + ".";
        if (!response.empty()) message += "\nResponse: " + response;
        return false;
    }

    return true;
}

bool ChapaPayment::extractJsonString(const string& json, const string& key, string& value) {
    value = "";
    string pattern = "\"" + key + "\"";
    int pos = (int)json.find(pattern);
    if (pos < 0) return false;

    pos = (int)json.find(':', pos + (int)pattern.size());
    if (pos < 0) return false;

    pos++;
    while (pos < (int)json.size() && (json[pos] == ' ' || json[pos] == '\t' || json[pos] == '\r' || json[pos] == '\n')) pos++;
    if (pos >= (int)json.size() || json[pos] != '"') return false;

    pos++;
    while (pos < (int)json.size()) {
        char ch = json[pos++];
        if (ch == '\\' && pos < (int)json.size()) {
            char next = json[pos++];
            if (next == 'n') value += '\n';
            else if (next == 'r') value += '\r';
            else if (next == 't') value += '\t';
            else value += next;
        } else if (ch == '"') {
            return true;
        } else {
            value += ch;
        }
    }

    return false;
}

bool ChapaPayment::initializeCheckout(double amount,
                                      const string& buyerUsername,
                                      int listingId,
                                      string& checkoutUrl,
                                      string& message) {
    checkoutUrl = "";
    message = "";

    string secretKey;
    if (!readSecretKey(secretKey)) {
        message = "Chapa secret key is missing. Set CHAPA_SECRET_KEY or create chapa_secret_key.txt in the project folder.";
        return false;
    }

    string txRef;
    string payload = buildPayload(amount, buyerUsername, listingId, txRef);

    string response;
    if (!postInitialize(secretKey, payload, response, message)) {
        return false;
    }

    if (!extractJsonString(response, "checkout_url", checkoutUrl) || checkoutUrl.empty()) {
        message = "Chapa response did not include a checkout URL.\nResponse: " + response;
        return false;
    }

    message = "Chapa checkout initialized successfully. Transaction Reference: " + txRef;
    return true;
}
