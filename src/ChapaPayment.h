#ifndef CHAPA_PAYMENT_H
#define CHAPA_PAYMENT_H

#include <string>

class ChapaPayment {
public:
    static bool initializeCheckout(double amount,
                                   const std::string& buyerUsername,
                                   int listingId,
                                   std::string& checkoutUrl,
                                   std::string& message);

private:
    static bool readSecretKey(std::string& secretKey);
    static std::string trim(const std::string& value);
    static std::string escapeJson(const std::string& value);
    static std::string buildPayload(double amount,
                                    const std::string& buyerUsername,
                                    int listingId,
                                    std::string& txRef);
    static bool postInitialize(const std::string& secretKey,
                               const std::string& payload,
                               std::string& response,
                               std::string& message);
    static bool extractJsonString(const std::string& json,
                                  const std::string& key,
                                  std::string& value);
};

#endif
