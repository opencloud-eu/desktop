import re

from helpers.SyncHelper import get_socket_connection
from helpers.AppHelper import app
from helpers.Utils import wait_for
from helpers.ConfigHelper import get_config


def get_file_context_menus(resource):
    menu_items = []
    socket_connect = get_socket_connection()
    socket_connect.sendCommand(f'GET_MENU_ITEMS:{resource}\n')
    if not socket_connect.read_socket_data_with_timeout(0.1):
        return menu_items
    for line in socket_connect.get_available_responses():
        if line == 'GET_MENU_ITEMS:END':
            break
        if line.startswith('MENU_ITEM:'):
            item = line.split("::")[1]
            menu_items.append(item)
    return menu_items


def wait_for_context_menu_items(resource, expected_items, timeout=None):
    if timeout is None:
        timeout = get_config('max_timeout')
    actual_items = []

    def all_items_present():
        nonlocal actual_items
        actual_items = get_file_context_menus(resource)
        return all(item in actual_items for item in expected_items)

    result = wait_for(all_items_present, timeout=timeout, interval=0.5)
    return result, actual_items


def copy_private_link(resource):
    socket_connect = get_socket_connection()
    socket_connect.sendCommand(f'COPY_PRIVATE_LINK:{resource}\n')


def get_clipboard_content():
    return app().get_native_clipboard_text()


def wait_for_new_clipboard_text(previous, pattern, timeout=None):
    if timeout is None:
        timeout = get_config('min_timeout')
    content = ""
    last_error = None

    def clipboard_matches():
        nonlocal content, last_error
        try:
            content = get_clipboard_content()
            last_error = None
        except Exception as e:
            last_error = e
            return False
        return content != previous and re.fullmatch(pattern, content) is not None

    result = wait_for(clipboard_matches, timeout=timeout, interval=0.5)
    return result, content, last_error
