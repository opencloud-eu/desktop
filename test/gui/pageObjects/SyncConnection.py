from types import SimpleNamespace
from appium.webdriver.common.appiumby import AppiumBy as By
from selenium.common.exceptions import NoSuchElementException, WebDriverException
from helpers.ConfigHelper import get_config, get_app_env, is_linux, is_windows
from helpers.ConfigHelper import get_config
from helpers.AppHelper import app
from helpers.Utils import wait_for


class SyncConnection:
    ACCOUNT_CONNECTION_CONTAINER = SimpleNamespace(by=By.NAME, selector="Sync connections")
    ACCOUNT_CONNECTION_ITEM = SimpleNamespace(by=By.XPATH, selector="//list_item")
    MENU_ITEM = SimpleNamespace(by=By.NAME, selector=None)
    CONFIRM_FOLDER_SYNC_CONNECTION_REMOVE = SimpleNamespace(by=By.NAME, selector="Remove Space")
    PERMISSION_ERROR_LABEL = SimpleNamespace(
        by=By.XPATH, selector="//label[contains(@name, 'permission')]"
    )

 
    @staticmethod
    def parse_sync_connection_name(sync_label):
        # Parse the sync name from the full label.
        # Actual label examples:
        # Personal,Success,Local folder: /tmp/opencloudtest/Alice/Personal
        # Personal,Success, some files were ignored.,Local folder: /tmp/opencloudtest/Alice/Personal
        #
        # Result: Personal
        sync_name = sync_label.split(":")[0]
        if "Success, some files were ignored." in sync_name:
            # grab everything from the fourth-to-last element to the start
            sync_name = sync_name.split(",")[-4::-1]
        else:
            # grab everything from the third-to-last element to the start
            sync_name = sync_name.split(",")[-3::-1]
        # reverse the order to get the correct sequence
        return ",".join(sync_name[::-1])

    @staticmethod
    def get_current_account_connection():
        connections = app().find_elements(
            SyncConnection.ACCOUNT_CONNECTION_CONTAINER.by,
            SyncConnection.ACCOUNT_CONNECTION_CONTAINER.selector,
        )

        for connection in connections:
            if is_linux():
                is_active = connection.get_attribute("showing") == "true"
            elif is_windows():
                is_active = connection.is_displayed()
            else:
                raise NotImplementedError("Unsupported platform")

            if is_active:
                return connection
        return None
        
    @staticmethod
    def open_menu(sync_connection):
        connection = None
        connection_elements = SyncConnection.get_sync_connections()
        if not connection_elements:
            raise NoSuchElementException("No sync connections found")

        for con in connection_elements:
            sync_name = SyncConnection.parse_sync_connection_name(con.get_name())
            if sync_name == sync_connection:
                connection = con
                break
        if connection is None:
            raise NoSuchElementException(f"Sync connection '{sync_connection}' not found")
        connection.native_click(button='right')

    @staticmethod
    def perform_action(action, sync_connection=None):
        if sync_connection is None:
            sync_connection = get_config('syncConnectionName')
        SyncConnection.open_menu(sync_connection)
        app().find_element(SyncConnection.MENU_ITEM.by, action).click()

    @staticmethod
    def force_sync():
        SyncConnection.perform_action("Force sync now")

    @staticmethod
    def pause_sync():
        SyncConnection.perform_action("Pause sync")

    @staticmethod
    def resume_sync():
        SyncConnection.perform_action("Resume sync")

    @staticmethod
    def choose_what_to_sync():
        SyncConnection.perform_action("Choose what to sync")

    @staticmethod
    def get_sync_connections():
        active_account = SyncConnection.get_current_account_connection()
        return active_account.find_elements(
            SyncConnection.ACCOUNT_CONNECTION_ITEM.by,
            SyncConnection.ACCOUNT_CONNECTION_ITEM.selector,
        )

    @staticmethod
    def get_sync_connection_list():
        connections = []
        connection_elements = SyncConnection.get_sync_connections()
        for con in connection_elements:
            sync_name = SyncConnection.parse_sync_connection_name(con.get_name())
            connections.append(sync_name)
        return connections

    @staticmethod
    def is_sync_in_progress(sync_folder):
        connection = SyncConnection.get_current_account_connection()
        try:
            connection.find_element(
                By.NAME,
                "{sync_folder},Queued,Local folder: {sync_path}{sync_folder}".format(
                    sync_folder=sync_folder,
                    sync_path=get_config('currentUserSyncPath'),
                ),
                timeout=get_config("lowest_timeout"),
            )
            return True
        except NoSuchElementException:
            return False
        except WebDriverException as e:
            if "NoneType" in str(e):
                return False

    @staticmethod
    def remove_folder_sync_connection(sync_connection):
        SyncConnection.perform_action("Remove Space", sync_connection=sync_connection)

    @staticmethod
    def confirm_folder_sync_connection_removal():
        app().find_element(
            SyncConnection.CONFIRM_FOLDER_SYNC_CONNECTION_REMOVE.by,
            SyncConnection.CONFIRM_FOLDER_SYNC_CONNECTION_REMOVE.selector,
        ).click()

    @staticmethod
    def wait_for_error_label(to_exist=True):
        """Wait for permission error label to appear or disappear"""

        def check_label():
            try:
                app().find_element(
                    SyncConnection.PERMISSION_ERROR_LABEL.by,
                    SyncConnection.PERMISSION_ERROR_LABEL.selector,
                    timeout=get_config("lowest_timeout"),
                )
                return True
            except (NoSuchElementException, WebDriverException):
                return False

        status = wait_for(
            lambda: check_label() == to_exist,
            get_config("max_timeout"),
        )
        if not status:
            action = "appear" if to_exist else "disappear"
            raise AssertionError(f"Permission error label did not {action}")

    @staticmethod
    def get_permission_error_message():
        """Get the permission error message text"""
        SyncConnection.wait_for_error_label(True)  # Wait for label to appear
        element = app().find_element(
            SyncConnection.PERMISSION_ERROR_LABEL.by,
            SyncConnection.PERMISSION_ERROR_LABEL.selector,
        )
        return str(element.text)
