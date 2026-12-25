from cart import total


def invoice(customer, prices):
    return f"{customer} owes {total(prices):.2f}"
