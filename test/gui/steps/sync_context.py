import time
import os.path as path
from behave import when as When, then as Then, given as Given
from sure import ensure

from pageObjects.SyncConnectionWizard import SyncConnectionWizard
from pageObjects.Toolbar import Toolbar
from pageObjects.Activity import Activity
from pageObjects.SyncConnection import SyncConnection
from pageObjects.Settings import Settings
from helpers.ConfigHelper import set_config
from helpers.SyncHelper import (
    wait_for_resource_to_sync,
    wait_for_resource_to_have_sync_error,
)
from helpers.SetupClientHelper import (
    get_current_user_sync_path,
    get_temp_resource_path,
    set_current_user_sync_path,
    substitute_inline_codes,
    get_resource_path,
)
from helpers.FilesHelper import convert_path_separators_for_os
from helpers.TableParser import table_hashes, table_raw, validate_table_headers


def _check_activities(context, not_synced=False, should_exist=True):
    field = "status" if not_synced else "action"
    activities = table_hashes(context.table)
    for activity in activities:
        activity["account"] = substitute_inline_codes(activity["account"])
        has_activity = Activity.has_activity(
            activity["resource"], activity[field], activity["account"]
        )
        with ensure(
            'Activity should exist: {0} | {1} | {2}',
            activity["resource"],
            activity[field],
            activity["account"],
        ):
            if should_exist:
                has_activity.should.be.true
            else:
                has_activity.should.be.false


@Given('the user has paused the file sync')
def step(context):
    SyncConnection.pause_sync()


@When('the user resumes the file sync on the client')
def step(context):
    SyncConnection.resume_sync()


@When('the user force syncs the files')
def step(context):
    SyncConnection.force_sync()


@When('the user waits for the files to sync')
def step(context):
    wait_for_resource_to_sync(get_resource_path('/'), force_sync=True)


@When('the user waits for the files to sync without force sync')
def step(context):
    wait_for_resource_to_sync(get_resource_path('/'))


@When('the user waits for {resource_type:ResourceType} "{resource}" to be synced')
def step(context, resource_type, resource):
    resource = get_resource_path(resource)
    wait_for_resource_to_sync(convert_path_separators_for_os(resource), resource_type)
    Toolbar.wait_toolbar_enabled()


@When(r'the user waits for (file|folder) "([^"]*)" to have sync error', regexp=True)
def step(context, resource_type, resource):
    resource = get_resource_path(resource)
    wait_for_resource_to_have_sync_error(resource, resource_type)


@When(r'user "([^"]*)" waits for (file|folder) "([^"]*)" to have sync error', regexp=True)
def step(context, username, resource_type, resource):
    resource = get_resource_path(resource, username)
    wait_for_resource_to_have_sync_error(resource, resource_type)


@When('the user opens the activity tab')
def step(context):
    Toolbar.open_activity()


@When('the user opens the settings tab')
def step(context):
    Toolbar.open_settings_tab()


@When('the user enables sync of hidden files in the settings')
def step(context):
    Toolbar.open_settings_tab()
    Settings.set_sync_hidden_files(True)


@Then('the table of conflict warnings should include file "{filename}"')
def step(context, filename):
    Activity.has_conflict_file(filename)


@Then('the {resource_type:ResourceType} "{resource_name}" should be blacklisted')
def step(context, resource_type, resource_name):
    with ensure(f'{resource_type.capitalize()} is blacklisted'):
        Activity.is_resource_blacklisted(resource_name).should.be.true


@Then('the file "|any|" should be ignored')
def step(context, filename):
    with ensure("File is not ignored"):
        Activity.is_resource_ignored(filename).should.be.true


@Then('the file "{filename}" should be excluded')
def step(context, filename):
    with ensure('File is Excluded'):
        Activity.is_resource_excluded(filename).should.be.true


@When('the user selects "{tab_name}" tab in the activity')
def step(context, tab_name):
    Activity.open_tab(tab_name)


@Then('the toolbar should have the following tabs:')
def step(context):
    tabs = table_raw(context.table)
    for row in tabs:
        tab_name = row[0]
        with ensure('Tab not found: {0}', tab_name):
            Toolbar.has_tab(tab_name).should.be.true


@When('the user selects only the following folders to sync:')
def step(context):
    folders = []
    for row in context.table:
        folders.append(row[0])
    SyncConnectionWizard.deselect_all_remote_folders()
    SyncConnectionWizard.select_folders_to_sync(folders, new_sync_connection_wizard=True)


@When('the user sorts the folder list by "{header_text}"')
def step(context, header_text):
    if (header_text := header_text.capitalize()) in ['Size', 'Name']:
        SyncConnectionWizard.sort_by(header_text)
    else:
        raise ValueError("Sorting by '" + header_text + "' is not supported.")


@Then('the sync all checkbox should be checked')
def step(context):
    with ensure(
        'Sync all checkbox is checked',
    ):
        SyncConnectionWizard.is_root_folder_checked().should.be.true


@Then('the following folders should be displayed in the selective sync wizard:')
def step(context):
    validate_table_headers(context.table, ["folder"])
    folders = [row["folder"] for row in table_hashes(context.table)]
    actual_folders = SyncConnectionWizard.get_selective_sync_folders_list()

    for folder in folders:
        with ensure(f'Folder "{folder}" should exist but not found in the list: {actual_folders}'):
            actual_folders.should.contain(folder)


@Then('the following folders should not be displayed in the selective sync wizard:')
def step(context):
    validate_table_headers(context.table, ["folder"])
    folders = [row["folder"] for row in table_hashes(context.table)]
    actual_folders = SyncConnectionWizard.get_selective_sync_folders_list()

    for folder in folders:
        with ensure(f'Folder "{folder}" should not exist but found in the list: {actual_folders}'):
            actual_folders.should_not.contain(folder)


@Then('the folders should be in the following order:')
def step(context):
    row_index = 0
    for row_index, row in enumerate(context.table):
        expected_folder = row[0]
        actual_folder = SyncConnectionWizard.get_item_name_from_row(row_index)
        with ensure(f"Expected '{expected_folder}', got '{actual_folder}'"):
            actual_folder.should.be.equal(expected_folder)


@When('the user selects "{space_name}" space in sync connection wizard')
def step(context, space_name):
    SyncConnectionWizard.select_space(space_name)
    SyncConnectionWizard.next_step()
    set_config('syncConnectionName', space_name)


@When('the user sets the sync path in sync connection wizard')
def step(context):
    SyncConnectionWizard.set_sync_path()


@When('the user sets the temp folder "{folder_name}" as local sync path in sync connection wizard')
def step(context, folder_name):
    sync_path = get_temp_resource_path(folder_name)
    SyncConnectionWizard.set_sync_path(sync_path)
    set_current_user_sync_path(sync_path)


@When('the user syncs the "{space_name}" space')
def step(context, space_name):
    set_config('syncConnectionName', space_name)
    SyncConnectionWizard.set_sync_path(get_current_user_sync_path())
    SyncConnectionWizard.sync_space(space_name)


@When('the user syncs the another space "{space_name}"')
def step(context, space_name):
    set_config('syncConnectionName', space_name)
    SyncConnectionWizard.open_add_space_wizard()
    SyncConnectionWizard.sync_space(space_name)


@Then('the settings tab should have the following options in the general section:')
def step(context):
    settings = table_raw(context.table)
    for row in settings:
        setting = row[0]
        with ensure('General setting not found: {0}', setting):
            Settings.has_general_setting(setting).should.be.true


@Then('the settings tab should have the following options in the advanced section:')
def step(context):
    settings = table_raw(context.table)
    for row in settings:
        setting = row[0]
        with ensure('Advanced setting not found: {0}', setting):
            Settings.has_advanced_setting(setting).should.be.true


@Then('the settings tab should have the following options in the network section:')
def step(context):
    settings = table_raw(context.table)
    for row in settings:
        setting = row[0]
        with ensure('Network setting not found: {0}', setting):
            Settings.has_network_setting(setting).should.be.true


@When('the user opens the about dialog')
def step(context):
    Settings.open_about_dialog()


@Then('the about dialog should be opened')
def step(context):
    with ensure('About dialog is not opened.'):
        Settings.has_about_dialog().should.be.true


@When('the user closes the about dialog')
def step(context):
    Settings.close_about_dialog()


@When('the user adds the folder sync connection')
def step(context):
    SyncConnectionWizard.add_sync_connection()


@When('user "{username}" opens the add space wizard')
def step(context, username):
    Toolbar.open_account(username)
    SyncConnectionWizard.open_add_space_wizard()


@When('user unselects all the remote folders')
def step(context):
    SyncConnectionWizard.deselect_all_remote_folders()


@When('the user navigates back in the sync connection wizard')
def step(context):
    SyncConnectionWizard.back()


@When('the user removes "{sync_connection}" sync connection')
def step(context, sync_connection):
    SyncConnection.remove_folder_sync_connection(sync_connection)
    SyncConnection.confirm_folder_sync_connection_removal()


@Then('the file "{file_name}" should have status "{status}" in the activity tab')
def step(context, file_name, status):
    Activity.has_sync_status(file_name, status)


@Then('the add space button should be disabled')
def step(context):
    with ensure('Add space Button to open sync connection wizard should be disabled'):
        SyncConnectionWizard.is_add_space_button_enabled().should.be.false


@When('the user checks the activities of account "{account}"')
def step(context, account):
    account = substitute_inline_codes(account)
    Activity.select_synced_filter(account)


@Then('the following activities should be displayed in synced table')
def step(context):
    _check_activities(context)


@Then('the following activities should be displayed in not synced table')
def step(context):
    _check_activities(context, not_synced=True)


@Then('the following activities should not be displayed in synced table')
def step(context):
    _check_activities(context, should_exist=False)


@Then('the following activities should not be displayed in not synced table')
def step(context):
    _check_activities(context, not_synced=True, should_exist=False)


@When('the user unchecks the "{filter_option}" filter')
def step(context, filter_option):
    Activity.select_not_synced_filter(filter_option)


@Then('the following error message should appear in the client')
def step(context):
    expected_error_message = context.text

    actual_error_message = SyncConnection.get_permission_error_message()

    # wait for error message to disappear
    SyncConnection.wait_for_error_label(False)

    with ensure(
        f'Expected error message: "{expected_error_message}" but got: "{actual_error_message}"'
    ):
        expected_error_message.should.equal(actual_error_message)


@When('the user waits for "{wait_for}" seconds')
@Given('the user has waited for "{wait_for}" seconds')
def step(context, wait_for):
    time.sleep(float(wait_for))


@When('user "{username}" opens the selective sync wizard')
def step(context, username):
    Toolbar.open_account(username)
    SyncConnection.choose_what_to_sync()


@When('the user unselects the following folders to sync in "Choose what to sync" window:')
def step(context):
    SyncConnection.choose_what_to_sync()
    folders = []
    for row in context.table:
        folders.append(row[0])
    SyncConnectionWizard.unselect_folders_to_sync(folders, new_sync_connection_wizard=False)


@When('the user selects the following folders to sync in "Choose what to sync" window:')
def step(context):
    SyncConnection.choose_what_to_sync()
    folders = []
    for row in context.table:
        folders.append(row[0])
    SyncConnectionWizard.select_folders_to_sync(folders, new_sync_connection_wizard=False)


@Then('user "{username}" should have the following sync connections:')
def step(context, username):
    validate_table_headers(context.table, ['space'])
    connections = [con['space'] for con in table_hashes(context.table)]

    Toolbar.open_account(username)
    actual_connections = SyncConnection.get_sync_connection_list()
    for connection in connections:
        with ensure(f'Connection "{connection}" is not in the list "{actual_connections}"'):
            actual_connections.should.contain(connection)

        sync_path = get_resource_path(space=connection)
        with ensure(f"Sync should exist but it does not: {sync_path}"):
            path.isdir(sync_path).should.be.true


@Then('user "{username}" should not have the following sync connections:')
def step(context, username):
    validate_table_headers(context.table, ['space'])
    connections = [con['space'] for con in table_hashes(context.table)]

    Toolbar.open_account(username)
    actual_connections = SyncConnection.get_sync_connection_list()
    for connection in connections:
        with ensure(f'Connection "{connection}" is not in the list "{actual_connections}"'):
            actual_connections.should_not.contain(connection)


@Then('the following spaces should not exist in the add-space wizard')
def step(context):
    validate_table_headers(context.table, ['space'])
    spaces_to_check = [con['space'] for con in table_hashes(context.table)]

    spaces = SyncConnectionWizard.get_spaces_list()
    for space in spaces_to_check:
        with ensure(f'Space "{space}" should not exist but it does'):
            spaces.should_not.contain(space)
