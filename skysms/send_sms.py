import requests

url = "https://skysms.skyio.site/api/v1/sms/send"

headers = {
    "X-API-Key": "sk_RfSGHdYGAMc7vT9YvDwZLFV3BMGJ6oYW",
    "Content-Type": "application/json"
}

payload = {
    "phone_number": "+639058122818",
    "message": "Hello from SkySMS!"
}

response = requests.post(url, headers=headers, json=payload)

print("Status Code:", response.status_code)
print("Response:", response.text)