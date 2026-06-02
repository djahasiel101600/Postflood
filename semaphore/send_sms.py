import requests

url = "https://api.semaphore.co/api/v4/messages"

payload = {
    "apikey": "afc4be27786dea14beeb52649e27f44b",
    "number": "09058122818",
    "message": "InfoSys: You have a new notification. Please check your account for details.",
}

response = requests.post(url, data=payload)

print(response.status_code)
print(response.json())