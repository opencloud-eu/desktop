from types import SimpleNamespace
from appium.webdriver.common.appiumby import AppiumBy as By
from selenium.webdriver.common.keys import Keys

from helpers.ConfigHelper import is_windows, get_config
from helpers.SetupClientHelper import get_current_user_sync_path
from helpers.AppHelper import app


class SyncConnectionWizard:
    if is_windows():
        CHOOSE_LOCAL_SYNC_FOLDER = SimpleNamespace(
            by=By.XPATH,
            selector="//Edit[@Name='Select a local folder to synchronize your Spaces to:']",
        )
        ADD_SYNC_CONNECTION_BUTTON = SimpleNamespace(
            by=By.XPATH,
            selector="//Window[@Name='Add Space']//Button[@Name='Add Space']",
        )
    else:
        CHOOSE_LOCAL_SYNC_FOLDER = SimpleNamespace(
            by=By.ACCESSIBILITY_ID,
            selector="localFolderLineEdit",
        )
        ADD_SYNC_CONNECTION_BUTTON = SimpleNamespace(
            by=By.XPATH, selector="//dialog[@name='Add Space']//*[@name='Add Space']"
        )
    SELECTIVE_SYNC_TABLE = SimpleNamespace(
        by=By.XPATH, selector='//filler[@name="Choose what to sync"]'
    )
    BACK_BUTTON = SimpleNamespace(by=By.NAME, selector="< Back")
    NEXT_BUTTON = SimpleNamespace(by=By.NAME, selector="Next >")
    SELECTIVE_SYNC_ROOT_FOLDER = SimpleNamespace(by=By.NAME, selector=None)
    SELECTIVE_SYNC_TREE_FOLDER = SimpleNamespace(
        by=By.XPATH,
        selector="//table_cell[@name and contains(@states, 'checkable') and @name!='{space}']",
    )
    SELECTIVE_SYNC_TABLE_CELL = SimpleNamespace(by=By.XPATH, selector='//table_cell')
    SELECTIVE_SYNC_TREE_HEADER = SimpleNamespace(by=By.NAME, selector='{header}')
    CANCEL_FOLDER_SYNC_CONNECTION_WIZARD = SimpleNamespace(by=By.NAME, selector="Cancel")
    SPACES_LIST = SimpleNamespace(by=By.NAME, selector="Spaces list")
    SPACES_LIST_ITEM = SimpleNamespace(by=By.XPATH, selector="//list_item")
    SPACE_NAME_SELECTOR = SimpleNamespace(by=By.NAME, selector="{space_name},")
    ADD_SPACE_BUTTON = SimpleNamespace(by=By.NAME, selector='Add Space')

    @staticmethod
    def set_sync_path_oc(sync_path):
        if not sync_path:
            sync_path = get_current_user_sync_path()
        sync_path_input = app().find_element(
            SyncConnectionWizard.CHOOSE_LOCAL_SYNC_FOLDER.by,
            SyncConnectionWizard.CHOOSE_LOCAL_SYNC_FOLDER.selector,
        )
        sync_path_input.clear()
        sync_path_input.send_keys(sync_path)
        SyncConnectionWizard.next_step()

    @staticmethod
    def set_sync_path(sync_path=""):
        SyncConnectionWizard.set_sync_path_oc(sync_path)

    @staticmethod
    def next_step():
        next_button = app().find_element(
            SyncConnectionWizard.NEXT_BUTTON.by,
            SyncConnectionWizard.NEXT_BUTTON.selector,
        )
        if not next_button.is_enabled():
            raise AssertionError("Next button is not enabled")
        next_button.click()

    @staticmethod
    def back():
        app().find_element(
            SyncConnectionWizard.BACK_BUTTON.by,
            SyncConnectionWizard.BACK_BUTTON.selector,
        ).click()

    @staticmethod
    def deselect_all_remote_folders():
        root = app().find_element(
            SyncConnectionWizard.SELECTIVE_SYNC_ROOT_FOLDER.by,
            get_config('syncConnectionName'),
        )
        root.native_click()
        root.native_send_keys(Keys.SPACE)  # uncheck the root folder

    @staticmethod
    def sort_by(header_text):
        element = app().find_element(
            SyncConnectionWizard.SELECTIVE_SYNC_TREE_HEADER.by,
            SyncConnectionWizard.SELECTIVE_SYNC_TREE_HEADER.selector.format(header=header_text),
        )
        element.native_click()

    @staticmethod
    def add_sync_connection():
        app().find_element(
            SyncConnectionWizard.ADD_SYNC_CONNECTION_BUTTON.by,
            SyncConnectionWizard.ADD_SYNC_CONNECTION_BUTTON.selector,
        ).click()

    @staticmethod
    def get_item_name_from_row(row_index):
        elements = app().find_elements(
            SyncConnectionWizard.SELECTIVE_SYNC_TREE_FOLDER.by,
            SyncConnectionWizard.SELECTIVE_SYNC_TREE_FOLDER.selector.format(
                space=get_config("syncConnectionName")
            ),
        )
        return str(elements[row_index].text)

    @staticmethod
    def get_selective_sync_folders_list():
        folders = []
        table = app().find_element(
            SyncConnectionWizard.SELECTIVE_SYNC_TABLE.by,
            SyncConnectionWizard.SELECTIVE_SYNC_TABLE.selector,
        )
        # Table format:
        # Personal      | %size%
        #   folder1     | %size%
        #     subfolder | %size%
        #   folder3     | %size%
        #
        # List:
        # [
        #   "Personal",
        #   "%size%",
        #   "folder1",
        #   "%size%",
        #   "subfolder",
        #   "%size%",
        #   "folder2",
        #   "%size%",
        # ]
        table_cells = table.find_elements(
            SyncConnectionWizard.SELECTIVE_SYNC_TABLE_CELL.by,
            SyncConnectionWizard.SELECTIVE_SYNC_TABLE_CELL.selector,
        )
        # iterate with step of 2 to get only the folder names, skipping the size cells
        for idx in range(0, len(table_cells), 2):
            cell = table_cells[idx]
            folders.append(cell.text)
        return folders

    @staticmethod
    def is_root_folder_checked():
        element = app().find_element(
            SyncConnectionWizard.SELECTIVE_SYNC_ROOT_FOLDER.by,
            get_config("syncConnectionName"),
        )
        return element.get_attribute("checked") == "true"

    @staticmethod
    def cancel_folder_sync_connection_wizard():
        app().find_element(
            SyncConnectionWizard.CANCEL_FOLDER_SYNC_CONNECTION_WIZARD.by,
            SyncConnectionWizard.CANCEL_FOLDER_SYNC_CONNECTION_WIZARD.selector,
        ).click()

    @staticmethod
    def get_spaces_list():
        spaces = []
        list_container = app().find_element(
            SyncConnectionWizard.SPACES_LIST.by,
            SyncConnectionWizard.SPACES_LIST.selector,
        )
        space_elements = list_container.find_elements(
            SyncConnectionWizard.SPACES_LIST_ITEM.by,
            SyncConnectionWizard.SPACES_LIST_ITEM.selector,
        )
        for space in space_elements:
            sync_name = space.get_name()
            # Parse the sync name from the full label.
            # Actual label: Personal,
            # Result: Personal
            sync_name = sync_name.split(",")[0]
            spaces.append(sync_name)
        return spaces

    @staticmethod
    def select_space(space_name):
        spaces_list = app().find_element(
            SyncConnectionWizard.SPACES_LIST.by,
            SyncConnectionWizard.SPACES_LIST.selector,
        )
        space_item = spaces_list.find_element(
            SyncConnectionWizard.SPACE_NAME_SELECTOR.by,
            SyncConnectionWizard.SPACE_NAME_SELECTOR.selector.format(space_name=space_name),
        )
        space_item.click()
        is_selected = (
            space_item.is_selected()
            if is_windows()
            else space_item.get_attribute("selected") == "true"
        )
        if not is_selected:
            raise AssertionError("Failed to select the space: " + space_name)

    @staticmethod
    def open_add_space_wizard():
        app().find_element(
            SyncConnectionWizard.ADD_SPACE_BUTTON.by,
            SyncConnectionWizard.ADD_SPACE_BUTTON.selector,
        ).click()

    @staticmethod
    def sync_space(space_name):
        SyncConnectionWizard.select_space(space_name)
        if not is_windows():
            SyncConnectionWizard.next_step()
        SyncConnectionWizard.add_sync_connection()

    @staticmethod
    def get_local_sync_path():
        element = app().find_element(
            SyncConnectionWizard.CHOOSE_LOCAL_SYNC_FOLDER.by,
            SyncConnectionWizard.CHOOSE_LOCAL_SYNC_FOLDER.selector,
        )
        return str(element.text)

    @staticmethod
    def is_add_space_button_enabled():
        element = app().find_element(
            SyncConnectionWizard.ADD_SPACE_BUTTON.by,
            SyncConnectionWizard.ADD_SPACE_BUTTON.selector,
        )
        return element.is_enabled()

    @staticmethod
    def get_relative_folder_element(target_folder, parent_row):
        possible_els = app().find_elements(By.NAME, target_folder)
        for folder in possible_els:
            if folder.rect["x"] > parent_row:
                return folder
        return None

    @staticmethod
    def toggle_folder_selection(folders, select=True):
        expected_state = "true" if select else "false"

        for folder_path in folders:
            parents = folder_path.strip("/").split("/")
            target_folder = parents.pop()

            parent_element = None
            parent_position = 0
            target_element = None
            for idx, parent in enumerate(parents):
                p_elements = app().find_elements(By.NAME, parent)
                next_item = parents[idx + 1] if idx + 1 < len(parents) else target_folder
                # select nested folders based on the position of the parent folder
                for p_element in p_elements:
                    if p_element.rect["x"] >= parent_position and (
                        select or p_element.get_attribute("checked") == 'true'
                    ):
                        parent_element = p_element
                        parent_position = p_element.rect["x"]
                        break

                parent_element.native_double_click()  # expand the folder
                target_element = SyncConnectionWizard.get_relative_folder_element(
                    next_item, parent_position
                )

                # retry once if the folder is not expanded
                if not target_element or not target_element.is_displayed():
                    print('[WARN] Folder was not expanded, retrying with arrow key')
                    # expand using arrow key
                    parent_element.native_click()
                    parent_element.native_send_keys(Keys.ARROW_RIGHT)
                    # try to get the next target again
                    target_element = SyncConnectionWizard.get_relative_folder_element(
                        next_item, parent_position
                    )
                if not target_element or not target_element.is_displayed():
                    raise AssertionError(f'Failed to expand folder: {parent}')

            if not target_element:
                target_element = SyncConnectionWizard.get_relative_folder_element(
                    target_folder, parent_position
                )
            is_checked = target_element.get_attribute("checked")
            # return early if the folder is already in the expected state.
            if is_checked == expected_state:
                return

            target_element.native_click()
            if not target_element.is_selected():
                raise AssertionError(f"Failed to focus folder: {target_folder}")
            target_element.native_send_keys(Keys.SPACE)  # toggle the folder selection

            is_checked = target_element.get_attribute("checked")
            if is_checked != expected_state:
                raise AssertionError(
                    f"Failed to {'select' if select else 'unselect'} folder: {folder_path}"
                )

    @staticmethod
    def confirm_choose_what_to_sync_selection():
        app().find_element(By.NAME, "OK").click()

    @staticmethod
    def __handle_folder_selection(folders, should_select, new_sync_connection_wizard):
        SyncConnectionWizard.toggle_folder_selection(folders, should_select)

        if new_sync_connection_wizard:
            SyncConnectionWizard.add_sync_connection()
        else:
            SyncConnectionWizard.confirm_choose_what_to_sync_selection()

    @staticmethod
    def unselect_folders_to_sync(folders, new_sync_connection_wizard=False):
        SyncConnectionWizard.__handle_folder_selection(
            folders,
            should_select=False,
            new_sync_connection_wizard=new_sync_connection_wizard,
        )

    @staticmethod
    def select_folders_to_sync(folders, new_sync_connection_wizard=False):
        SyncConnectionWizard.__handle_folder_selection(
            folders,
            should_select=True,
            new_sync_connection_wizard=new_sync_connection_wizard,
        )
