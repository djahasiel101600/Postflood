# from twilio.rest import Client
# account_sid = 'ACd596a6fbecb59f41c7fa1c952ed4b6f8'
# auth_token = '214344b1be4412b3bfe1543dcdcc9a8b'
# client = Client(account_sid, auth_token)
# message = client.messages.create(
#     to='09058122818'
# )
# print(message.sid)


# /usr/bin/env python
# Download the twilio-python library from twilio.com/docs/libraries/python
import os
from twilio.rest import Client

# Find these values at https://twilio.com/user/account
# To set up environmental variables, see http://twil.io/secure
account_sid = 'ACd596a6fbecb59f41c7fa1c952ed4b6f8'
auth_token = '214344b1be4412b3bfe1543dcdcc9a8b'

client = Client(account_sid, auth_token)

client.api.account.messages.create(
    to="+639058122818",
    from_="+19785408355",
    body="Hello there!")